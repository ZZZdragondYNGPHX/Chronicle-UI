#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
export PERL5LIB="$root/reference/.perl5/lib/perl5${PERL5LIB:+:$PERL5LIB}"
if ! perl -MXML::LibXML -MXML::LibXSLT -e 1 2>/dev/null; then
    # Quotes inside MakeMaker options preserve the workspace's space in its path.
    export PERL_MM_USE_DEFAULT=1
    export PERL_MM_OPT="INSTALL_BASE='$root/reference/.perl5'"
    export PERL_MB_OPT="--install_base '$root/reference/.perl5'"
    cpan -T XML::LibXML XML::LibXSLT
fi
perl "$root/reference/dfhack/library/xml/codegen.pl" \
    "$root/reference/dfhack/library/xml" "$root/reference/dfhack/library/include/df"
