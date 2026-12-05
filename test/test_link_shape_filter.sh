#!/usr/bin/env bash
# Fixture test for test/link_shape_filter.sh.
#
# Needs no SDK, no object files and no python, so it runs on the Windows runner
# too — where the bug this test pins was the only place it showed up.
#
# The fixture is real `nm -C` output, not invented text: the "U" lines came
# from compiling a declared-never-defined function, a declared-never-defined
# member and a declared-never-defined virtual OVERRIDE, and the "w" lines were
# copied from the MinGW CI log that reported them as failures.

here="$(cd "$(dirname "$0")" && pwd)"
filter="$here/link_shape_filter.sh"
pass=0
fail=0

check() {   # check <label> <expected> <actual>
    if [ "$2" = "$3" ]; then
        pass=$((pass+1))
    else
        fail=$((fail+1))
        printf '    FAIL %s\n      expected: %s\n      actual:   %s\n' "$1" "$2" "$3"
    fi
}

fixture() {
cat <<'EOF'
                 U plainMissing(int)
                 U Inl::declaredOnly()
                 U UIManager::noBody()
                 U redDot::fold::ContainerWidget::neverDefined()
                 U vtable for Impl
                 U typeinfo for Impl
                 U vtable for redDot::fold::FoldViewportWidget
                 U rack::engine::Module::onReset()
                 U vtable for rack::app::ModuleWidget
                 U typeinfo for rack::widget::Widget
                 U std::__throw_bad_alloc()
                 U std::__throw_length_error(char const*)
                 U operator new(unsigned long)
                 U operator delete(void*)
                 U memcpy
                 U nvgBeginPath
                 U glGenTextures
                 U _Unwind_Resume
                        w auto std::__detail::_Synth3way::operator()<int*, int*>(int* const&, int* const&) const
                        w auto std::__detail::_Synth3way::operator()<StraitsLaneExpander**, StraitsLaneExpander**>(StraitsLaneExpander** const&, StraitsLaneExpander** const&) const
                        w bool std::operator==<std::_List_iterator<rack::widget::Widget*> >(std::reverse_iterator<std::_List_iterator<rack::widget::Widget*> > const&, std::reverse_iterator<std::_List_iterator<rack::widget::Widget*> > const&)
                        w dotModular::MonotoneCurve::Point* std::construct_at<dotModular::MonotoneCurve::Point, dotModular::MonotoneCurve::Point const&>(dotModular::MonotoneCurve::Point*, dotModular::MonotoneCurve::Point const&)
                        w float* std::construct_at<float, float const&>(float*, float const&)
                        w int* std::construct_at<int, int const&>(int*, int const&)
0000000000001234 T someonesDefinition()
0000000000005678 W aWeakDefinition()
EOF
}

got="$(fixture | bash "$filter")"

# ---- the whole result, exactly -------------------------------------------
want="$(printf '%s\n' \
    'Impl' \
    'Inl::declaredOnly()' \
    'UIManager::noBody()' \
    'plainMissing(int)' \
    'redDot::fold::ContainerWidget::neverDefined()' \
    'redDot::fold::FoldViewportWidget' | sort -u)"
check "full result" "$want" "$got"

# ---- and each rule on its own, so a failure says WHICH rule broke --------
has() { printf '%s\n' "$got" | grep -qxF "$1" && echo yes || echo no; }

# 1. weak undefined is not a link failure: none of the six "w" lines survive
check "no weak symbols reported" "0" \
      "$(printf '%s\n' "$got" | grep -cE '_Synth3way|construct_at|_List_iterator' || true)"

# 2. an undefined virtual OVERRIDE is reported, via its vtable
check "vtable for our class IS reported"        "yes" "$(has 'Impl')"
check "vtable for a rack class is NOT reported" "no"  "$(has 'rack::app::ModuleWidget')"

# 3. a global-scope class is reported — this is the UIManager hole that the
#    allow-list version missed
check "no-namespace symbol IS reported" "yes" "$(has 'UIManager::noBody()')"

# externals the host binary supplies
check "rack:: method NOT reported"  "no" "$(has 'rack::engine::Module::onReset()')"
check "std:: throw NOT reported"    "no" "$(has 'std::__throw_bad_alloc()')"
check "operator new NOT reported"   "no" "$(has 'operator new(unsigned long)')"

# C symbols: libc, NanoVG, OpenGL
check "libc NOT reported"   "0" "$(printf '%s\n' "$got" | grep -cxF 'memcpy' || true)"
check "nanovg NOT reported" "0" "$(printf '%s\n' "$got" | grep -cxF 'nvgBeginPath' || true)"
check "opengl NOT reported" "0" "$(printf '%s\n' "$got" | grep -cxF 'glGenTextures' || true)"

# definitions are not wants, whatever their type letter
check "T definition NOT reported" "0" "$(printf '%s\n' "$got" | grep -cF 'someonesDefinition' || true)"
check "W definition NOT reported" "0" "$(printf '%s\n' "$got" | grep -cF 'aWeakDefinition'   || true)"

# a clean tree must come out empty AND exit 0 (no pipefail trap)
empty="$(printf '                 U memcpy\n' | bash "$filter")"; rc=$?
check "clean input yields nothing" "" "$empty"
check "clean input exits 0"        "0" "$rc"

if [ "$fail" -eq 0 ]; then
    printf '  \033[32m✓\033[0m  test_link_shape_filter           %d passed, 0 failed\n' "$pass"
    exit 0
else
    printf '  \033[31m✗\033[0m  test_link_shape_filter           %d passed, %d failed\n' "$pass" "$fail"
    exit 1
fi
