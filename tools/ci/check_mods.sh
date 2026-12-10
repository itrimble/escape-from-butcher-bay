#!/bin/sh
# Build every external code mod against EfbbModApi and prove it links no game
# symbols.  Runs on macOS and Linux (the CI checks job and a developer's box).
set -eu

root=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/efbb-mods.XXXXXX")
trap 'rm -rf "$tmp"' EXIT INT TERM
failed=0
count=0

os=$(uname -s)
case "$os" in
    Darwin) suffix=dylib; link="-dynamiclib" ;;
    Linux)  suffix=so;    link="-shared" ;;
    *) echo "check_mods: unsupported OS $os" >&2; exit 2 ;;
esac

is_allowed() {
    case "$1" in
        # C runtime and libm, with and without the Mach-O leading underscore.
        _access|access|_atof|atof|_getenv|getenv|_setenv|setenv|\
        _snprintf|snprintf|_malloc|malloc|_free|free|_memcpy|memcpy|\
        _memset|memset|_strlen|strlen|_strcmp|strcmp|_strncpy|strncpy|\
        _printf|printf|_fprintf|fprintf|_puts|puts|\
        _atanf|atanf|_atan2f|atan2f|_cosf|cosf|_sinf|sinf|_tanf|tanf|\
        _fabsf|fabsf|_sqrtf|sqrtf|_powf|powf|_floorf|floorf|_ceilf|ceilf|\
        _fmodf|fmodf|_expf|expf|_logf|logf|_log2f|log2f|_log10f|log10f|\
        _fminf|fminf|_fmaxf|fmaxf|_copysignf|copysignf|_roundf|roundf)
            return 0 ;;
        # Compiler-inserted weak references.
        ___stack_chk_fail|__stack_chk_fail|\
        ___stack_chk_guard|__stack_chk_guard|\
        ___snprintf_chk|__snprintf_chk|___memcpy_chk|__memcpy_chk|\
        ___memset_chk|__memset_chk|___strcpy_chk|__strcpy_chk|\
        ___strncpy_chk|__strncpy_chk|___sprintf_chk|__sprintf_chk|\
        __gmon_start__|__cxa_finalize|_ITM_deregisterTMCloneTable|\
        _ITM_registerTMCloneTable|dyld_stub_binder)
            return 0 ;;
        *) return 1 ;;
    esac
}

for ini in "$root"/mods/*/mod.ini; do
    [ -f "$ini" ] || continue
    dir=$(dirname "$ini")
    name=$(sed -n 's/^plugin[[:space:]]*=[[:space:]]*//p' "$ini" | head -n 1 | tr -d '[:space:]')
    count=$((count + 1))
    if [ -z "$name" ]; then
        echo "FAIL $ini: no plugin = entry" >&2
        failed=1
        continue
    fi
    if grep -q '^\[hooks\]' "$ini"; then
        echo "FAIL $ini: external plugin must not use [hooks]" >&2
        failed=1
    fi
    src="$dir/$name.c"
    if [ ! -f "$src" ]; then
        echo "FAIL $ini: missing $src" >&2
        failed=1
        continue
    fi
    out="$tmp/$name.$suffix"
    if ! cc -std=gnu11 -fPIC $link -I"$root/src" -I"$root/mods/include" -o "$out" "$src" -lm; then
        echo "FAIL $name: compile failed" >&2
        failed=1
        continue
    fi
    if [ "$os" = Darwin ]; then
        undef=$(nm -u "$out" | awk '{print $NF}')
    else
        undef=$(nm -D --undefined-only "$out" | awk '{print $NF}')
    fi
    game=0
    for sym in $undef; do
        sym=${sym%@*}
        if is_allowed "$sym"; then
            continue
        fi
        case "$sym" in
            sub_*|*World*|*Client*|*Wnd*|CXR_*|xbox_*|*NV2A*)
                echo "FAIL $name: game symbol $sym" >&2 ;;
            *)
                echo "FAIL $name: unexpected undefined symbol $sym" >&2 ;;
        esac
        game=1
    done
    [ "$game" -eq 0 ] || failed=1
done

if [ "$count" -eq 0 ]; then
    echo "FAIL no mods/*/mod.ini found" >&2
    exit 1
fi
if [ "$failed" -ne 0 ]; then
    exit 1
fi
echo "mods: $count plugins compile and link no game symbols"
