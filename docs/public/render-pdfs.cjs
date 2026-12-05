const { spawnSync } = require("node:child_process");
const { copyFileSync, mkdtempSync, readFileSync, readdirSync, rmSync, statSync, writeFileSync } = require("node:fs");
const { tmpdir } = require("node:os");
const { dirname, join, sep } = require("node:path");
const { pathToFileURL } = require("node:url");
const { marked } = require("marked");
const { PDFDict, PDFDocument, PDFHexString, PDFName } = require("pdf-lib");

const publicDir = __dirname;
const outputDir = dirname(publicDir);
const chrome = process.env.STARLIGHT_CHROME || (process.platform === "darwin"
  ? "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
  : "google-chrome");
const books = [
  { folder: "manual", label: "Manual", introduction: "Run the sandbox and build a scene through the Starlight API." },
  { folder: "architecture", label: "Architecture", introduction: "Follow a frame through resource publication, pass recording, and presentation." },
];
const stylesheet = readFileSync(join(publicDir, "print.css"), "utf8");
async function fixRepeatedBookmarks(path, html) {
  const headings = new Set(Array.from(html.matchAll(/<h[123][^>]*>([^<]+)<\/h[123]>/g), match => match[1]));
  const pdf = await PDFDocument.load(readFileSync(path), { updateMetadata: false });
  const first = PDFName.of("First");
  const next = PDFName.of("Next");
  const title = PDFName.of("Title");
  let changed = false;

  function visit(parent) {
    for (let item = parent?.lookupMaybe(first, PDFDict); item; item = item.lookupMaybe(next, PDFDict)) {
      const label = item.lookup(title)?.decodeText();
      const half = label?.slice(0, label.length / 2);
      // Chrome can repeat the title of a heading at a forced page break.
      if (headings.has(half) && label === half + half) {
        item.set(title, PDFHexString.fromText(half));
        changed = true;
      }
      visit(item);
    }
  }

  visit(pdf.catalog.lookupMaybe(PDFName.of("Outlines"), PDFDict));
  if (changed) {
    writeFileSync(path, await pdf.save());
  }
}

async function renderBooks(workDir) {
  for (const { folder, label, introduction } of books) {
    const sourceDir = join(publicDir, folder);
    const chapters = readdirSync(sourceDir).filter(name => /^\d{2}-.+\.md$/.test(name)).sort();
    if (chapters.length === 0) {
      throw new Error(`No numbered Markdown chapters in ${sourceDir}`);
    }

    const entries = chapters.map(name => {
      const source = readFileSync(join(sourceDir, name), "utf8");
      const heading = source.match(/^# (.+)$/m)?.[1];
      if (!heading) {
        throw new Error(`Missing chapter heading in ${name}`);
      }
      return { id: encodeURIComponent(name.slice(0, -3)), heading, source };
    });
    const sourceUrl = pathToFileURL(sourceDir + sep);
    const content = entries.map(({ id, source }) => {
      const body = marked.parse(source).replaceAll(
        /(<img\b[^>]*\bsrc=")([^"]+)(")/g,
        (_, before, src, after) => before + new URL(src, sourceUrl).href + after,
      );
      return `<article id="${id}">${body}</article>`;
    }).join("\n");
    const htmlPath = join(workDir, `${folder}.html`);
    const pdfPath = join(workDir, `${folder}.pdf`);
    const documentUrl = pathToFileURL(htmlPath).href;
    const contents = entries.map(({ id, heading }) => {
      return `<li><a href="#${id}">${marked.parseInline(heading)}</a></li>`;
    }).join("\n");
    const title = `Starlight ${label}`;
    const html = `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; img-src file:; style-src 'unsafe-inline'">
<title>${title}</title>
<style>${stylesheet}
@page { @bottom-left { content: "${title}"; } }
</style>
</head>
<body>
<header class="book-title">Starlight</header>
<nav class="contents" aria-label="Contents">
<h1>${label}</h1>
<p>${introduction}</p>
<h2>Contents</h2>
<ul>${contents}</ul>
</nav>
<main>${content}</main>
</body>
</html>`;
    writeFileSync(htmlPath, html);
    const result = spawnSync(chrome, [
      "--headless", "--no-first-run", "--disable-background-networking",
      "--no-pdf-header-footer", "--generate-pdf-document-outline",
      `--user-data-dir=${join(workDir, "chrome")}`, `--print-to-pdf=${pdfPath}`,
      documentUrl,
    ], { encoding: "utf8" });
    if (result.error || result.status !== 0 || !statSync(pdfPath, { throwIfNoEntry: false })?.size) {
      throw new Error(`Could not render ${title}: ${result.error ?? result.stderr}`);
    }
    await fixRepeatedBookmarks(pdfPath, content);
  }

  for (const { folder } of books) {
    const destination = join(outputDir, `${folder}.pdf`);
    copyFileSync(join(workDir, `${folder}.pdf`), destination);
    console.log(destination);
  }
}

const workDir = mkdtempSync(join(tmpdir(), "starlight-pdf-"));
renderBooks(workDir)
  .catch(error => {
    console.error(error.message);
    process.exitCode = 1;
  })
  .finally(() => rmSync(workDir, { recursive: true, force: true }));
