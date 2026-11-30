#ifndef NV2A_RT_DEPTH_PROVENANCE_H
#define NV2A_RT_DEPTH_PROVENANCE_H

/* Evidence about the most recent depth-writing draw during one scanout
 * interval. Pointer equality is a useful necessary check, not proof of
 * matching scene content or complete depth coverage. */
typedef struct {
    const void *depth_target;
    const void *depth_texture;
    const void *color_target;
    unsigned writes;
} Nv2aRtDepthProvenance;

/* The last scene selection is usable only while both the target slot and its
 * texture are the same resources observed by a depth-writing scene draw. */
typedef struct {
    const void *depth_target;
    const void *depth_texture;
} Nv2aRtDepthSelection;

static inline void nv2a_rt_depth_selection_note(Nv2aRtDepthSelection *s,
                                                 const void *target, const void *texture)
{
    if (s) {
        s->depth_target = target;
        s->depth_texture = texture;
    }
}

static inline void nv2a_rt_depth_selection_invalidate(Nv2aRtDepthSelection *s, const void *target)
{
    if (s && target && s->depth_target == target)
        nv2a_rt_depth_selection_note(s, 0, 0);
}

static inline int nv2a_rt_depth_selection_matches(const Nv2aRtDepthSelection *s,
                                                    const void *target, const void *texture)
{
    return s && target && texture && s->depth_target == target && s->depth_texture == texture;
}

static inline void nv2a_rt_depth_provenance_reset(Nv2aRtDepthProvenance *p)
{
    if (p) {
        p->depth_target = 0; p->depth_texture = 0; p->color_target = 0; p->writes = 0;
    }
}

static inline void nv2a_rt_depth_provenance_note(Nv2aRtDepthProvenance *p,
                                                  const void *depth_target,
                                                  const void *depth_texture,
                                                  const void *color_target)
{
    if (!p || !depth_target || !depth_texture) return;
    p->depth_target = depth_target;
    p->depth_texture = depth_texture;
    p->color_target = color_target;
    if (p->writes != ~0u) p->writes++;
}

static inline int nv2a_rt_depth_provenance_matches_depth(const Nv2aRtDepthProvenance *p,
                                                           const void *depth_target,
                                                           const void *depth_texture)
{
    return p && p->writes && p->depth_target == depth_target && p->depth_texture == depth_texture;
}

#endif
