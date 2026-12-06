# Release content

This directory carries the publishable side of a milestone.  It is a draft
until the post is merged and signed in the product-diary repository.

```
blog/<date>-<slug>/
  <slug>.md              the longform post
  promo-facts.json       the Remotion facts: real numbers and local images
  assets/                screenshots, video, poster, source captures
x/media/<date>/
  remotion/              rendered promotion clips, stills and manifest
  x-draft.json           the X thread draft
x/posts.md               the project's running X draft log
```

## Commands

```sh
# refresh the same-boot proof from a real game run
EFBB_BIN=$PWD/build/EscapeFromButcherBay \
  tools/content/capture_evidence.sh content/blog/2026-12-05-wider-cell-block/wider-cell-block.md

# render the promotion clips, check the post, validate the X draft when live
tools/content/build_content.sh \
  content/blog/2026-12-05-wider-cell-block/wider-cell-block.md 2026-12-05 wider-cell-block
```

`PRODUCT_DIARY_DIR` points at the product-diary checkout (default
`~/projects/product-diary`).  The release workflow runs the same two scripts in
`game-build.yml` and uploads the folder as `efbb-content-<sha>`.

## Rules

- The checker is `~/.agents/skills/product-diary-blog/scripts/blog-check.sh`;
  it must print `PASS`.
- The X draft is validated with `bin/x-publish.mjs --dry-run` only after the
  blog URL is live; before that the script records `pending-publication`.
- Nothing here publishes itself.  Pushing, signing, deploying and posting stay
  manual, with the product-diary gates.
- Promotion clips are edited comparisons or charts, not gameplay recordings.
  Say so in the caption.  Real gameplay footage stays in `pipeline/` until a
  clip is deliberately cut and checked for motion.
