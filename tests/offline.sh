#!/bin/sh
# Checks that need no network and no login.
B="$1"; export YIKE_HOME="$(mktemp -d)"; trap 'rm -rf "$YIKE_HOME"' EXIT; bad=0
offset=$(python3 -c "import hashlib;print(int(hashlib.md5(b'123abc1700000000').hexdigest()[:8],16)%(1000000-262144+1))")
million=$(python3 -c "import hashlib;print(hashlib.md5(b'a'*1000000).hexdigest())")
want="d41d8cd98f00b204e9800998ecf8427e
900150983cd24fb0d6963f7d28e17f72
$million
aGVsbG8=
/我的_photo_1_.jpg
$offset
86399
x"
got="$("$B" selftest)"
[ "$got" = "$want" ] && echo "ok   primitives" || { echo "FAIL primitives"; echo "$got"; bad=1; }
code() { exp=$1; shift; "$B" "$@" >/dev/null 2>&1; r=$?; [ $r = "$exp" ] && echo "ok   exit $exp: $*" || { echo "FAIL exit $r, wanted $exp: $*"; bad=1; }; }
code 0 --help
code 0 --version
code 2
code 2 nonsense
code 2 list --bogus
code 2 list --from 2026-02-30
code 2 list --limit -1
code 2 list --limit 5x
code 2 delete 123
code 2 delete abc --yes
code 2 upload /no/such/file
code 2 search
code 3 list
code 3 whoami
exit $bad
