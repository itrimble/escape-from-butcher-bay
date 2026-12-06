#!/bin/sh
# Build the release content for a longform post:
#   - render the Remotion promotion clips from the post's facts file
#   - copy the blog cut and poster into the post assets
#   - run the product-diary blog checker
#   - validate the X draft when the blog URL is already live
# It never publishes, deploys or posts.  The release workflow uploads the
# resulting post, media and X draft as artifacts for review.
set -eu

root=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
post=${1:?usage: build_content.sh <post.md> <YYYY-MM-DD> <slug>}
date=${2:?usage: build_content.sh <post.md> <YYYY-MM-DD> <slug>}
slug=${3:?usage: build_content.sh <post.md> <YYYY-MM-DD> <slug>}
post_dir=$(dirname "$post")
assets="$post_dir/assets"
facts="$post_dir/promo-facts.json"
product_diary=${PRODUCT_DIARY_DIR:-$HOME/projects/product-diary}
checker=${BLOG_CHECKER:-$HOME/.agents/skills/product-diary-blog/scripts/blog-check.sh}
x_out=${X_OUT:-$root/content/x/media/$date}
render="$x_out/remotion"
manifest="$x_out/content-manifest.json"

for path in "$post" "$facts" "$product_diary/remotion/scripts/render-all-formats.mjs" "$checker"; do
    if [ ! -e "$path" ]; then
        echo "content: missing $path" >&2
        exit 2
    fi
done
mkdir -p "$render" "$assets"

echo "content: rendering $slug from $facts"
node "$product_diary/remotion/scripts/render-all-formats.mjs" \
    --facts "$facts" --out "$render" --formats blog-square,x-landscape

for file in "$slug-blog-square.mp4" "$slug-blog-square-poster.png"; do
    if [ ! -f "$render/$file" ]; then
        echo "content: render did not produce $file" >&2
        exit 1
    fi
    cp "$render/$file" "$assets/$file"
done

echo "content: checking the post"
bash "$checker" "$post" "$assets" "$date"

x_status=pending-publication
if curl -fsS -o /dev/null "https://blog.remnantsecurity.com/$slug/$date/"; then
    echo "content: validating the X draft against the live URL"
    node "$product_diary/bin/x-publish.mjs" --dry-run "$x_out/x-draft.json"
    x_status=pass
else
    echo "content: blog URL is not live yet; the X draft stays pending"
fi

python3 - "$manifest" "$post" "$date" "$slug" "$render/render-manifest.json" "$x_out/x-draft.json" "$x_status" <<'PY'
import json
import sys
from pathlib import Path

out, post, date, slug, render, x_draft, x_status = sys.argv[1:]
Path(out).write_text(json.dumps({
    "post": post,
    "date": date,
    "slug": slug,
    "render_manifest": render,
    "x_draft": x_draft,
    "x_validation": x_status,
    "blog_check": "pass",
    "published": False,
}, indent=2) + "\n")
PY

echo "content: artifacts under $x_out and $(dirname "$post")"
