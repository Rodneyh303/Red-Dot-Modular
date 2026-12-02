#!/usr/bin/env bash
# Reads `nm -C -u` output on stdin.  Writes, one per line, the symbols our own
# objects NEED and that therefore must be DEFINED by one of them.  Whatever
# comes out of here is a link failure waiting to happen.
#
# Every rule below was a bug first.  Read the reasons before changing one.
#
# 1. STRONG UNDEFINED ONLY — type "U", never "w" or "v".
#    Linux nm prints only "U".  MinGW nm also prints WEAK undefined refs:
#    GCC's operator<=> synthesis helpers (std::__detail::_Synth3way) and
#    std::construct_at instantiations.  A weak undefined reference does not
#    fail a link; the linker resolves it to 0 or discards it.  The first
#    version of this filter stripped only a leading "U ", so those lines kept
#    their "w " and the deny-list — anchored at ^ — never matched them.
#    Windows CI reported 12 weak std symbols as failures; Linux and macOS
#    passed, because they never emitted them.
#
# 2. DECORATORS ARE STRIPPED, NOT DENIED.
#    An undefined virtual override does not appear under its own name.  It
#    appears as "vtable for Foo", because the vtable is the thing that needs
#    the address.  The first version had "vtable" in the deny-list, so it
#    dropped the exact shape this sweep was added to catch.  Strip the
#    decorator and judge the class behind it: "vtable for rack::Widget" is the
#    host's, "vtable for SandsFold" is ours.
#
# 3. DENY-LIST, NOT ALLOW-LIST.
#    An allow-list of our prefixes (redDot::|Monsoon|Sands|...) passed the
#    mutant that was supposed to prove it: UIManager sits in no namespace and
#    was on no list, so a declared-never-defined UIManager method went
#    unreported by a gate that printed success.  A plugin object may
#    legitimately leave rack::, the std lib, libc and the compiler's support
#    symbols undefined — the host binary supplies those — and nothing else.
#
# KNOWN LIMIT, deliberately left: nm -C prints a RETURN TYPE for template
# instantiations ("auto std::__detail::...", "float* std::construct_at<...>").
# One leading return-type token is handled.  A return type containing a space
# ("std::vector<int, std::allocator<int> > ourNs::ourFn()") is not, so a
# missing template instantiation of ours returning such a type can be
# mis-filed as external and go unreported.  Non-template symbols carry no
# return type at all, and that is every case this gate has actually caught.
#
# Tested by test/test_link_shape_filter.sh, which runs with no SDK and no
# python, so it also covers the Windows runner.

# No `set -e` and no pipefail on purpose: a clean tree filters everything out,
# and the last grep then exits 1.  That is success here, not failure.

sed -n 's/^[[:space:]]*U[[:space:]][[:space:]]*//p' \
| sed -E 's/^(vtable|typeinfo name|typeinfo|VTT|guard variable) for /@@CXX@@/
          s/^(non-virtual thunk|virtual thunk|covariant return thunk) to /@@CXX@@/' \
| grep -E '^@@CXX@@|::|\(' \
| sed 's/^@@CXX@@//' \
| grep -vE '^([^ ]+ )?(rack::|std::|__gnu_cxx::|__cxxabiv1::|__|_Unwind|operator new|operator delete)' \
| sort -u

exit 0
