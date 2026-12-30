#pragma once
#include <obs.h>
#include <cstring>

namespace streamveil {
// OBS also renders a scene as a source. Attach once to that compositor
// so layers and sources added later pass through the same filter.
inline bool protect_scene(obs_source_t *scene)
{
    if (!scene || !obs_scene_from_source(scene)) return false;
    bool exists = false;
    obs_source_enum_filters(scene, [](obs_source_t *, obs_source_t *filter, void *out) {
        if (std::strcmp(obs_source_get_unversioned_id(filter), "streamveil") == 0)
            *static_cast<bool *>(out) = true;
    }, &exists);
    if (exists) return true;
    auto filter = obs_source_create("streamveil", "StreamVeil Live", nullptr, nullptr);
    if (!filter) return false;
    obs_source_filter_add(scene, filter);
    bool attached = obs_filter_get_parent(filter) == scene;
    obs_source_release(filter);
    return attached;
}
}
