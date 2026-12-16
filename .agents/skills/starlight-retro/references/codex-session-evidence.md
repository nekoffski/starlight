# Codex session evidence

Use a transcript or log path the operator provides directly. For a Desktop thread, use the Codex app's `read_thread` tool when available. Resolve a named thread through `list_threads` and confirm the project or working directory before reading the transcript. Page through turns and items using the returned cursors. Request tool outputs and expand truncated items when their contents affect a finding.

For a local Codex rollout, look for the selected session UUID in `sessions/` and `archived_sessions/` under `${CODEX_HOME:-$HOME/.codex}`. Match the filename suffix `-<session-id>.jsonl` and verify the identity and working directory from `session_meta`. A linked worktree may have a different path from the main checkout. If only a task title is available and the thread tools cannot resolve it, ask for the UUID or an export.

Index large JSONL rollouts before loading excerpts. For example, with `rollout` set to the selected path, this prints physical line numbers and event types while suppressing payload content.

```sh
jq -Rnr '
  foreach inputs as $record (0; . + 1;
    . as $line
    | ($record | try fromjson catch null)
    | [$line, (.timestamp // ""), (.type // "unreadable"), (.payload.type // "")]
    | @tsv
  )
' "$rollout"
```

- Use session metadata and turn context to locate the checkout, starting revision, and runtime constraints where recorded. Read bounded excerpts of user and assistant messages, tool calls and outputs, and relevant runtime events. Pair calls and outputs by call ID when present. Some events duplicate messages or tool activity, so count the underlying action once.
- Use terminal turn events, the transcript status, or the operator's stated cutoff to establish the completed range. Include closed attempts that failed or were cancelled and describe their outcome. When the invocation is in the same thread, exclude the retro turn itself.
- Record missing turns, compaction, truncation, inaccessible child transcripts, and unverified instruction versions when they affect a finding. If evidence is limited to an export without tool outputs, state which actions are self-reported. Ask for the minimum missing evidence if the available record cannot support a meaningful retro.
