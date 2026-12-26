#include "ViewportPicker.hh"

#include "scene/SceneSession.hh"
#include "starlight/scene/EntityBounds.hh"
#include "starlight/scene/SceneComponents.hh"

namespace sl::editor {
namespace {

struct SurfaceSelection {
    f32 nearestFraction{1};
    Opt<EntityView> owner;

    Result<void> consider(
        const Model& model, const Mat4f& entityToWorld,
        const Segment3f& segment, Opt<EntityView> eligibleOwner
    ) {
        const auto transforms = model.nodeTransforms(entityToWorld);
        if (not transforms) {
            return Error::unexpected(transforms.error());
        }

        for (size_t i = 0; i < model.nodes().size(); ++i) {
            const auto& node = model.nodes()[i];
            if (not node.mesh) {
                continue;
            }
            const auto& matrix = (*transforms)[i];
            for (const auto& part : node.mesh->parts()) {
                const auto& geometry = part.geometry;
                const auto& range = part.indexRange;
                const auto query =
                    range ? geometry.prepareQuery(segment, matrix, *range)
                          : geometry.prepareQuery(segment, matrix);
                if (not query) {
                    return Error::unexpected(query.error());
                }
                const auto hit = query->closestHit();
                if (hit && hit->fraction < nearestFraction) {
                    nearestFraction = hit->fraction;
                    owner = eligibleOwner;
                }
            }
        }
        return {};
    }
};

}  // namespace

Result<void> ViewportPicker::selectAt(
    SceneSession& session, const Segment3f& segment
) {
    if (not segment.valid()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Invalid viewport selection segment"
        );
    }

    Opt<EntityView> boxOwner;
    SurfaceSelection surface;
    f32 boxFraction = 1;
    for (const auto& entity : session.entities()) {
        const auto transform = entity.find<Transform>();
        if (not transform) {
            return Error::unexpected(transform.error());
        }
        if (not *transform) {
            continue;
        }
        const auto box = EntityBounds::worldBox(entity);
        if (not box) {
            return Error::unexpected(box.error());
        }
        const auto entry = box->raycast(segment);
        const auto component = entity.find<ModelComponent>();
        if (not component) {
            return Error::unexpected(component.error());
        }
        if (not *component) {
            if (entry && entry->fraction < boxFraction) {
                boxOwner = entity;
                boxFraction = entry->fraction;
            }
            continue;
        }

        // A missed authored box disqualifies the owner. Its visible triangles
        // still hide objects behind it, including custom boxes.
        const auto& model = *(*component)->model;
        const auto& matrix = (*transform)->entityToWorld();
        if (not entry) {
            const auto bounds = model.bounds().transformed(matrix);
            if (not bounds) {
                return Error::unexpected(bounds.error());
            }
            if (not bounds->raycast(segment)) {
                continue;
            }
        }
        const auto owner = entry ? Opt<EntityView>{entity} : Opt<EntityView>{};
        if (const auto result = surface.consider(model, matrix, segment, owner);
            not result) {
            return result;
        }
    }

    const bool boxInFront = boxFraction < surface.nearestFraction;
    return session.selectEntity(boxInFront ? boxOwner : surface.owner);
}

}  // namespace sl::editor
