#!/usr/bin/env bash
# Automated CLI tests: argument parsing, exit codes, JSON schema, input modes,
# progress modes, cache/tables commands and all method presets.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="${1:-$ROOT/build/cube-solver}"
if [ ! -x "$BIN" ]; then
  echo "error: CLI binary not found or not executable: $BIN" >&2
  exit 1
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
CACHE="$TMP/cache"
SCRAMBLE="R U R' U' F2 L D B' R2 U2"
FACELETS="UDRUUBFLBDLBURLBRLUDRUFRRBDDULDDFFRDLFRDLLUBFUFBFBRFBL"
PASS=0

pass() { PASS=$((PASS + 1)); echo "  ok  $1"; }
fail() { echo "FAIL: $*" >&2; exit 1; }

run_expect() {
  local want="$1"; shift
  set +e
  "$@" >"$TMP/last.out" 2>"$TMP/last.err"
  local got=$?
  set -e
  if [ "$got" -ne "$want" ]; then
    echo "FAIL: expected exit $want, got $got for: $*" >&2
    echo "--- stdout ---" >&2; cat "$TMP/last.out" >&2
    echo "--- stderr ---" >&2; cat "$TMP/last.err" >&2
    exit 1
  fi
}

# Validates a JSON result file. Usage: check_result FILE EXPECT_METHOD COMPLETE [key=value...]
check_result() {
  local file="$1" method="$2" complete="$3"; shift 3
  python3 - "$file" "$method" "$complete" "$@" <<'PY'
import json, sys
path, method, complete = sys.argv[1], sys.argv[2], sys.argv[3] == 'true'
d = json.load(open(path))
assert d.get('ok') is True, d.get('error', 'ok not true')
assert d.get('verified') is True, 'verified not true'
assert d.get('exitCode') == 0, 'exitCode'
assert d.get('method') == method, f"method {d.get('method')} != {method}"
assert d.get('complete') is complete, f"complete {d.get('complete')} != {complete}"
assert isinstance(d.get('solution'), str) and len(d['solution']) > 0
assert isinstance(d.get('stages'), list) and len(d['stages']) >= 1
assert d.get('htm', 0) > 0 and d.get('qtm', 0) >= d.get('htm', 0)
assert d.get('moveCount') == sum(len(s.get('moves', [])) for s in d['stages'])
for s in d['stages']:
    for k in ('index', 'id', 'name', 'alg', 'moves', 'moveCount', 'htm', 'qtm', 'case', 'fallback', 'note', 'nodes', 'elapsedMs'):
        assert k in s, f"stage missing {k}"
if complete:
    assert d.get('solved') is True, 'complete result must solve the cube'
for clause in sys.argv[4:]:
    key, _, val = clause.partition(':=')
    if not _:
        key, _, val = clause.partition('=')
    if key == 'stage':
        assert any(s['id'] == val for s in d['stages']), f"stage {val} missing: {[s['id'] for s in d['stages']]}"
    elif key == 'stage_seq':
        got = ','.join(s['id'] for s in d['stages'])
        assert got == val, f"stages {got} != {val}"
    elif key == 'bld.method':
        assert d.get('bld', {}).get('method') == val, d.get('bld')
    elif key == 'bld.groups':
        assert len(d.get('bld', {}).get('groups', [])) > 0
    elif key == 'bld.memo':
        b = d.get('bld', {})
        assert b.get('memo') and b.get('edgeMemo') and b.get('cornerMemo')
        assert len(b['edgeMemo']) == b.get('edgeLetters')
        assert len(b['cornerMemo']) == b.get('cornerLetters')
    elif key == 'singleStage':
        assert d.get('singleStage') == val, d.get('singleStage')
    elif key == 'stopAfter':
        assert d.get('stopAfter') == val, d.get('stopAfter')
    elif key == 'neutrality':
        assert d.get('neutrality') == val, d.get('neutrality')
    else:
        assert d.get(key) == val, f"{key}: {d.get(key)} != {val}"
PY
}

solve_json() {
  local name="$1"; shift
  "$BIN" solve "$SCRAMBLE" --json --progress none --cache-dir "$CACHE" "$@" >"$TMP/$name.json" 2>"$TMP/$name.err" || {
    echo "FAIL: solve $name exited non-zero" >&2
    cat "$TMP/$name.json" >&2; cat "$TMP/$name.err" >&2; exit 1
  }
  pass "solve $name"
}

echo "CLI tests"

# --- version / help / methods ---
run_expect 0 "$BIN" version
grep -q '^cube-solver 0.1.0' "$TMP/last.out" || fail "version output"
run_expect 0 "$BIN" --help
grep -q 'Usage:' "$TMP/last.out" || fail "help output"
run_expect 0 "$BIN" methods --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
ids = [m['id'] for m in d['methods']]
assert ids == ['optimal', 'cfop', 'roux', 'zz', 'petrus', 'bld'], ids
assert len(d['singleStages']) >= 25
assert 'zbll' in d['llPlans'] and 'coll_epll' in d['llPlans']
assert d.get('neutralityLabels', {}).get('fixed') == 'White'
assert d.get('neutralityLabels', {}).get('opposite') == 'White-Yellow'
assert d.get('neutralityLabels', {}).get('full') == 'Full CN'
assert d.get('searchDepths') == ['off', 'normal', 'extended']
PY
pass "methods --json"
run_expect 0 "$BIN" methods
grep -q 'Single stages' "$TMP/last.out" || fail "human methods output"

# --- main presets ---
solve_json cfop_default --method cfop
check_result "$TMP/cfop_default.json" cfop true stage_seq=cross,f2l,oll,pll

solve_json cfop_oll2 --method cfop --oll-looks 2 --pll-looks 2
check_result "$TMP/cfop_oll2.json" cfop true stage=eoll stage=ocll stage=cpll stage=epll

solve_json cfop_coll --method cfop --ll-plan coll_epll
check_result "$TMP/cfop_coll.json" cfop true stage=coll stage=epll

solve_json cfop_ollcp --method cfop --ll-plan ollcp_epll
check_result "$TMP/cfop_ollcp.json" cfop true stage=ollcp stage=epll

solve_json cfop_zbll --method cfop --ll-plan zbll
check_result "$TMP/cfop_zbll.json" cfop true stage=zbls stage=zbll

solve_json cfop_wv --method cfop --ll-plan wv
check_result "$TMP/cfop_wv.json" cfop true stage=wv

solve_json cfop_vhls --method cfop --ll-plan vhls
check_result "$TMP/cfop_vhls.json" cfop true stage=vhls stage=coll stage=epll

solve_json cfop_custom --method cfop --ll-plan custom --custom-chain "eoll,ocll,cpll,epll"
check_result "$TMP/cfop_custom.json" cfop true stage=eoll stage=ocll stage=cpll stage=epll

solve_json cfop_cn --method cfop --neutrality full
check_result "$TMP/cfop_cn.json" cfop true neutrality=full

solve_json cfop_white_yellow --method cfop --neutrality white-yellow --search-depth extended
check_result "$TMP/cfop_white_yellow.json" cfop true neutrality=opposite
python3 - "$TMP/cfop_white_yellow.json" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['neutralityLabel'] == 'White-Yellow', d.get('neutralityLabel')
assert d['searchDepth'] == 'extended', d.get('searchDepth')
assert d['solutionsFound'] >= 2, d.get('solutionsFound')
assert any(s['id'] == 'cross' for s in d['stages'])
PY
pass "neutrality alias + extended search JSON metadata"

solve_json cfop_search_off --method cfop --search-depth off
check_result "$TMP/cfop_search_off.json" cfop true
python3 - "$TMP/cfop_search_off.json" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['searchDepth'] == 'off' and d['solutionsFound'] == 1, (d.get('searchDepth'), d.get('solutionsFound'))
PY
pass "search-depth off is single candidate"

"$BIN" solve "U" --method cfop --neutrality white --stop-after cross --search-depth off --json --progress none --cache-dir "$CACHE" >"$TMP/cfop_white_cross_u.json" 2>"$TMP/cfop_white_cross_u.err" || fail "solve white cross U"
check_result "$TMP/cfop_white_cross_u.json" cfop false stage_seq=cross neutrality=fixed neutralityLabel=White
pass "fixed White solves white cross in engine frame (non-empty for U scramble)"

solve_json roux --method roux
check_result "$TMP/roux.json" roux true stage=fb stage=sb stage=cmll stage=lse_l4e

solve_json roux_eolr --method roux --roux-eolr
check_result "$TMP/roux_eolr.json" roux true stage=eolr stage=lse_l4e

solve_json zz --method zz --zz-cross --ll-plan coll_epll
check_result "$TMP/zz.json" zz true stage=eocross stage=coll stage=epll

solve_json petrus --method petrus --ll-plan oll_pll
check_result "$TMP/petrus.json" petrus true stage=p222 stage=p223 stage=eo stage=f2l stage=oll stage=pll

solve_json bld_m2 --method bld --bld-edges m2
check_result "$TMP/bld_m2.json" bld true bld.method=M2/OP bld.groups=1 bld.memo=1

solve_json bld_op --method bld --bld-edges op
check_result "$TMP/bld_op.json" bld true bld.method="Old Pochmann" bld.groups=1 bld.memo=1

# --- optimal + cache ---
solve_json optimal_fast --method optimal --optimal-mode fast --metric htm --no-cache
check_result "$TMP/optimal_fast.json" optimal true stage=optimal

solve_json optimal_proven --method optimal --optimal-mode optimal --metric htm
check_result "$TMP/optimal_proven.json" optimal true stage=optimal

solve_json optimal_qtm --method optimal --optimal-mode optimal --metric qtm
check_result "$TMP/optimal_qtm.json" optimal true stage=optimal

[ -f "$CACHE/kociemba_dist_v1.bin" ] || fail "optimal solve did not write cache file"
"$BIN" tables status --cache-dir "$CACHE" --json >"$TMP/tables_status.json" || fail "tables status exit"
python3 - "$TMP/tables_status.json" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['cached'] is True and d['valid'] is True and d['bytes'] > 0, d
PY
pass "kociemba cache persisted"

run_expect 0 "$BIN" tables clear --cache-dir "$CACHE" --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
assert json.load(open(sys.argv[1]))['cleared'] is True
PY
pass "tables clear"

run_expect 0 "$BIN" tables status --cache-dir "$CACHE" --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['cached'] is False, d
PY
pass "tables status after clear"

run_expect 0 "$BIN" tables build --cache-dir "$CACHE" --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['cached'] is True and d['bytes'] > 0, d
PY
pass "tables build"

# --- stop after / single stage ---
solve_json stop_cross --method cfop --stop-after cross
check_result "$TMP/stop_cross.json" cfop false stage_seq=cross stopAfter=cross
python3 - "$TMP/stop_cross.json" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['moveCount'] > 0 and d['solved'] is False
PY

solve_json single_cross --method cfop --single-stage cross
check_result "$TMP/single_cross.json" cfop false stage_seq=cross singleStage=cross

solve_json single_optimal --method optimal --single-stage optimal --optimal-mode fast --no-cache
check_result "$TMP/single_optimal.json" optimal false stage=optimal singleStage=optimal

# --- input modes ---
run_expect 0 "$BIN" solve --facelets "$FACELETS" --method cfop --json --progress none --cache-dir "$CACHE"
check_result "$TMP/last.out" cfop true
pass "facelets input"

printf '%s\n' "$SCRAMBLE" | "$BIN" solve - --method roux --json --progress none --cache-dir "$CACHE" >"$TMP/stdin.json"
check_result "$TMP/stdin.json" roux true
pass "stdin input"

run_expect 0 "$BIN" validate "$SCRAMBLE" --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['valid'] is True and d['facelets'] == 'UDRUUBFLBDLBURLBRLUDRUFRRBDDULDDFFRDLFRDLLUBFUFBFBRFBL', d
PY
pass "validate valid input"

run_expect 3 "$BIN" validate "R U Q" --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['valid'] is False and d.get('error'), d
PY
pass "validate invalid input"

# --- human output and progress modes ---
run_expect 0 "$BIN" solve "$SCRAMBLE" --method bld --progress none --cache-dir "$CACHE"
grep -q 'Status: VERIFIED' "$TMP/last.out" || fail "human output missing VERIFIED status"
grep -q 'Blindfolded (M2/OP):' "$TMP/last.out" || fail "human output missing BLD section"
pass "human output (BLD)"

run_expect 0 "$BIN" solve "$SCRAMBLE" --method optimal --optimal-mode fast --no-cache --jsonl --cache-dir "$CACHE"
python3 - "$TMP/last.out" "$TMP/last.err" <<'PY'
import json, sys
out = json.load(open(sys.argv[1]))
assert out['ok'] is True
lines = [json.loads(l) for l in open(sys.argv[2]) if l.strip()]
assert lines, 'no jsonl progress events'
assert all(l.get('type') == 'progress' for l in lines), lines[0]
assert any(l.get('kind') == 'table' for l in lines), 'missing table progress'
assert any(l.get('done') for l in lines), 'missing done progress'
assert any(l.get('kind') == 'search' for l in lines), 'missing search progress'
PY
pass "jsonl progress (optimal)"

run_expect 0 "$BIN" solve "$SCRAMBLE" --method cfop --progress none --no-progress --cache-dir "$CACHE"
[ ! -s "$TMP/last.err" ] || fail "--no-progress wrote to stderr: $(cat "$TMP/last.err")"
pass "--no-progress silent stderr"

# --- exit codes ---
run_expect 2 "$BIN" solve "$SCRAMBLE" --method nope --progress none
pass "exit 2 unknown method"
run_expect 2 "$BIN" solve "$SCRAMBLE" --method cfop --search-depth bogus --progress none
pass "exit 2 invalid search depth"
run_expect 2 "$BIN" solve "$SCRAMBLE" --method cfop --neutrality bogus --progress none
pass "exit 2 invalid neutrality"
run_expect 2 "$BIN" solve "$SCRAMBLE" --method cfop --ll-plan bogus --progress none
pass "exit 2 invalid ll-plan"
run_expect 2 "$BIN" solve "$SCRAMBLE" --method cfop --ll-plan custom --custom-chain "zbll,eoll" --progress none
pass "exit 2 invalid custom chain"
run_expect 2 "$BIN" solve "$SCRAMBLE" --method cfop --single-stage coll --progress none --cache-dir "$CACHE"
pass "exit 2 single-stage precondition failure"
run_expect 2 "$BIN" solve "$SCRAMBLE" --method cfop --single-stage cross --stop-after f2l --progress none
pass "exit 2 conflicting single-stage/stop-after"
run_expect 3 "$BIN" solve "R U Q" --progress none
pass "exit 3 unparseable scramble"
run_expect 3 "$BIN" solve --facelets "XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX" --json --progress none
pass "exit 3 invalid facelets"
run_expect 3 "$BIN" solve --facelets "UUUUUUUUURRRRRRRRRFFFFFFFFFDDDDDDDDDLLLLLLLLLBBBBBBBBR" --json --progress none
pass "exit 3 invalid cube state"
run_expect 4 "$BIN" solve "$SCRAMBLE" --method optimal --optimal-mode optimal --node-limit 1 --json --progress none --cache-dir "$CACHE"
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 4 and 'node limit' in d.get('error', ''), d
PY
pass "exit 4 node limit JSON"
run_expect 2 "$BIN" solve
pass "exit 2 missing input"
run_expect 2 "$BIN" bogus-command
pass "exit 2 unknown command"


# --- multi-puzzle registry / CLI ---
SQ1_SCRAMBLE="(-2,-1)/(3,0)/(-4,-3)/"
SQ1_STATE="22566799adde00bbc1ff83440"
SQ1_SOLVED="001223445667899abbcddeff1"

run_expect 0 "$BIN" puzzles --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
ps = {p['id']: p for p in d['puzzles']}
assert set(ps) == {'3x3','2x2','4x4','nxn','sq1','skewb','clock','megaminx','pyraminx','fto'}, sorted(ps)
implemented = {'3x3','2x2','4x4','nxn','sq1'}
assert {k for k, p in ps.items() if p['implemented']} == implemented, sorted(ps)
assert all(ps[k]['status'] == 'planned' and not ps[k]['implemented'] for k in ps if k not in implemented)
assert ps['nxn']['arbitrarySize'] is True
assert ps['sq1']['renderer'] == 'sq1'
for k in ('2x2','4x4','nxn'):
    assert ps[k]['renderer'] == 'cube3d', (k, ps[k]['renderer'])
assert {m['id'] for m in ps['2x2']['methods']} == {'optimal','ortega','lbl'}
assert {m['id'] for m in ps['4x4']['methods']} == {'reduction','yau'}
assert {m['id'] for m in ps['nxn']['methods']} == {'reduction','yau','beginner'}
assert [s['id'] for s in ps['nxn']['methods'][1]['stages']] == ['first_centers','cross_edges','remaining_centers','edge_pairing','three_by_three']
for k in ('2x2','4x4','nxn'):
    for m in ps[k]['methods']:
        assert m['implemented'] is True, (k, m['id'])
        assert m['beta'] is (m['id'] == 'yau'), (k, m['id'], m['beta'])
sq1m = {m['id']: m for m in ps['sq1']['methods']}
assert set(sq1m) == {'vandenbergh','lin'}
assert sq1m['lin']['beta'] is False and sq1m['vandenbergh']['beta'] is False
assert sq1m['vandenbergh']['implemented'] and sq1m['lin']['implemented']
assert [s['id'] for s in sq1m['vandenbergh']['stages']] == ['cubeshape','co','eo','cp','ep']
assert [s['id'] for s in sq1m['lin']['stages']] == ['cubeshape','obl','pbl']
for k in ('skewb','clock','megaminx','pyraminx','fto'):
    assert any(m['beta'] for m in ps[k]['methods']), k
PY
pass "puzzles --json registry metadata"

run_expect 0 "$BIN" puzzles
grep -q 'sq1 — Square-1 \[implemented\]' "$TMP/last.out" || fail "puzzles human missing implemented sq1"
grep -q 'lin — Lin' "$TMP/last.out" || fail "puzzles human missing Lin"
! grep -q 'lin (beta)' "$TMP/last.out" || fail "puzzles human still labels Lin beta"
grep -q 'yau (beta)' "$TMP/last.out" || fail "puzzles human missing beta yau label"
grep -q 'nxn — NxNxN \[implemented\]' "$TMP/last.out" || fail "puzzles human missing implemented nxn"
grep -q '4x4 — 4x4x4 \[implemented\]' "$TMP/last.out" || fail "puzzles human missing implemented 4x4"
grep -q '2x2 — 2x2x2 \[implemented\]' "$TMP/last.out" || fail "puzzles human missing implemented 2x2"
grep -q 'sarah (beta) \[planned\]' "$TMP/last.out" || fail "puzzles human missing planned beta label"
pass "puzzles human output"

run_expect 0 "$BIN" methods --puzzle sq1 --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['puzzle'] == 'sq1' and d['implemented'] is True, d
assert d['renderer'] == 'sq1' and '25-char' in d['stateFormat']
ms = {m['id']: m for m in d['methods']}
assert ms['lin']['beta'] is False and ms['vandenbergh']['beta'] is False
assert ms['vandenbergh']['implemented'] and ms['lin']['implemented']
assert [s['id'] for s in ms['vandenbergh']['stages']] == ['cubeshape','co','eo','cp','ep']
assert [s['id'] for s in ms['lin']['stages']] == ['cubeshape','obl','pbl']
assert ms['vandenbergh']['stopAfter'] == ['cubeshape','co','eo','cp','ep']
PY
pass "methods --puzzle sq1 --json"

run_expect 0 "$BIN" methods --puzzle sq1
grep -q 'lin — Lin' "$TMP/last.out" || fail "human methods missing Lin"
! grep -q '(beta)' "$TMP/last.out" || fail "human methods still labels an implemented Square-1 method beta"
grep -q 'Vandenbergh' "$TMP/last.out" || fail "human methods missing Vandenbergh"
pass "methods --puzzle sq1 human output"

run_expect 0 "$BIN" methods --puzzle 999x999 --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['puzzle'] == 'nxn' and d['implemented'] is True, d
assert d['status'] == 'implemented' and d['renderer'] == 'cube3d' and d['size'] == 999, d
ms = {m['id']: m for m in d['methods']}
assert ms['yau']['beta'] is True and ms['reduction']['beta'] is False
assert ms['beginner']['beta'] is False and ms['beginner']['implemented'] is True
PY
pass "methods --puzzle arbitrary NxN --json"

run_expect 0 "$BIN" methods --puzzle 100000x100000 --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['puzzle'] == 'nxn' and d['size'] == 100000, d
assert d['implemented'] is True and d['status'] == 'implemented', d
PY
pass "arbitrary NxN size not rejected for cap (methods)"

run_expect 0 "$BIN" validate --puzzle sq1 "$SQ1_SCRAMBLE" --json
python3 - "$TMP/last.out" "$SQ1_STATE" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['valid'] is True and d['puzzle'] == 'sq1', d
assert d['state'] == sys.argv[2], d
PY
pass "Square-1 validate scramble"

run_expect 0 "$BIN" validate --puzzle sq1 --state "$SQ1_STATE" --json
python3 - "$TMP/last.out" "$SQ1_STATE" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['valid'] is True and d['state'] == sys.argv[2], d
PY
pass "Square-1 validate canonical state"

run_expect 0 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle=sq1 --json --progress none
cp "$TMP/last.out" "$TMP/sq1_vdb.json"
check_result "$TMP/sq1_vdb.json" vandenbergh true stage_seq=cubeshape,co,eo,cp,ep
python3 - "$TMP/sq1_vdb.json" "$SQ1_STATE" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['puzzle'] == 'sq1' and d['beta'] is False and d['verified'] is True, d
assert d['solved'] is True and d['complete'] is True and d['exitCode'] == 0
assert d['inputState'] == sys.argv[2], d.get('inputState')
assert d['plan'] == ['cubeshape','co','eo','cp','ep']
assert d['htm'] == d['qtm'] == d['moveCount']
for s in d['stages']:
    assert s['id'] in d['plan'] and s['moveCount'] == len(s['moves'])
PY
pass "Square-1 solve Vandenbergh JSON"

run_expect 0 "$BIN" solve --puzzle sq1 --state "$SQ1_STATE" --json --progress none
cp "$TMP/last.out" "$TMP/sq1_state.json"
check_result "$TMP/sq1_state.json" vandenbergh true
python3 - "$TMP/sq1_state.json" "$TMP/sq1_vdb.json" <<'PY'
import json, sys
a = json.load(open(sys.argv[1])); b = json.load(open(sys.argv[2]))
assert a['inputState'] == b['inputState'] and a['solution'] == b['solution'], (a, b)
PY
pass "Square-1 --state solve matches scramble solve"

run_expect 0 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --method lin --json --progress none
cp "$TMP/last.out" "$TMP/sq1_lin.json"
check_result "$TMP/sq1_lin.json" lin true stage_seq=cubeshape,obl,pbl
python3 - "$TMP/sq1_lin.json" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['puzzle'] == 'sq1' and d['method'] == 'lin' and d['methodName'] == 'Lin'
assert d['beta'] is False and d['solved'] is True and d['complete'] is True, d
assert d['plan'] == ['cubeshape','obl','pbl'], d['plan']
PY
pass "Square-1 solve Lin JSON"

run_expect 0 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --method lin --progress none
grep -q 'Method: Lin$' "$TMP/last.out" || fail "Lin human output missing method line"
! grep -q '(beta)' "$TMP/last.out" || fail "Lin human output still beta-labelled"
grep -q 'Status: VERIFIED (full Square-1 solved)' "$TMP/last.out" || fail "Square-1 human status"
pass "Square-1 human output has no beta label"

run_expect 0 "$BIN" solve --puzzle sq1 --state "$SQ1_SOLVED" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['verified'] is True and d['solved'] is True and d['complete'] is True, d
assert d['solution'] == '' and d['htm'] == 0 and d['qtm'] == 0 and d['moveCount'] == 0, d
PY
pass "Square-1 solved state zero moves"

run_expect 0 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --stop-after cubeshape --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['verified'] is True and d['stopAfter'] == 'cubeshape', d
assert d['complete'] is False and d['solved'] is False, d
assert d['plan'] == ['cubeshape'] and [s['id'] for s in d['stages']] == ['cubeshape'], d
PY
pass "Square-1 stop-after cubeshape JSON"

run_expect 0 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --single-stage cubeshape --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['verified'] is True and d['singleStage'] == 'cubeshape', d
assert d['complete'] is False and d['stopAfter'] == '', d
assert d['plan'] == ['cubeshape'] and len(d['stages']) == 1, d
PY
pass "Square-1 single-stage cubeshape JSON"

run_expect 0 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --metric qtm --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['verified'] is True and d['htm'] == d['qtm'], d
PY
pass "Square-1 metric option accepted"

run_expect 2 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --single-stage co --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 2 and 'precondition failed' in d['error'], d
PY
pass "Square-1 exit 2 precondition failure JSON"

run_expect 2 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --single-stage co --stop-after cp --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 2 and 'cannot be combined' in d['error'], d
PY
pass "Square-1 exit 2 conflicting stop/single-stage"

run_expect 2 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --stop-after nope --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 2 and 'unknown stop-after' in d['error'], d
PY
pass "Square-1 exit 2 unknown stop-after"

run_expect 2 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --single-stage nope --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 2 and 'unknown single stage' in d['error'], d
PY
pass "Square-1 exit 2 unknown single-stage"

run_expect 2 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --method nope --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 2 and 'unknown method' in d['error'], d
PY
pass "Square-1 exit 2 unknown method"

run_expect 2 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --method cfop --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 2 and 'for Square-1' in d['error'], d
PY
pass "Square-1 rejects 3x3 method"

run_expect 2 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --neutrality full --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 2 and 'only supported for the 3x3x3' in d['error'], d
PY
pass "Square-1 rejects 3x3-only options"

run_expect 2 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --facelets "$FACELETS" --json --progress none
grep -q 'facelets is only supported for the 3x3x3' "$TMP/last.out" || fail "facelets rejection message"
pass "Square-1 rejects --facelets"

run_expect 2 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --metric bogus --progress none
pass "Square-1 rejects unknown metric"

run_expect 2 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --state "$SQ1_STATE" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 2 and 'cannot combine' in d['error'], d
PY
pass "Square-1 rejects conflicting inputs"

run_expect 3 "$BIN" validate --puzzle sq1 --state "(1,0)" --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['valid'] is False and 'canonical' in d['error'], d
PY
pass "Square-1 non-canonical --state exit 3"

run_expect 3 "$BIN" validate --puzzle sq1 --state "001223445667899abbcddeff" --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['valid'] is False and d.get('error'), d
PY
pass "Square-1 malformed state exit 3"

run_expect 3 "$BIN" solve --puzzle sq1 "R U" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 3 and d.get('error'), d
PY
pass "Square-1 invalid scramble exit 3"

run_expect 3 "$BIN" solve --puzzle sq1 "(2,0)/" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 3 and 'slash' in d['error'], d
PY
pass "Square-1 illegal slash exit 3"

run_expect 4 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --node-limit 1 --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 4 and 'node limit' in d['error'], d
PY
pass "Square-1 exit 4 node limit JSON"

run_expect 0 "$BIN" solve "$SQ1_SCRAMBLE" --puzzle sq1 --jsonl --cache-dir "$CACHE"
python3 - "$TMP/last.out" "$TMP/last.err" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['puzzle'] == 'sq1' and d['solved'] is True
lines = [json.loads(l) for l in open(sys.argv[2]) if l.strip()]
assert lines, 'missing Square-1 jsonl progress'
assert all(e.get('type') == 'progress' for e in lines), lines[0]
assert any(e.get('kind') == 'stage' and e.get('phase') == 'done' for e in lines)
assert any(e.get('kind') == 'done' and e.get('done') for e in lines)
PY
pass "Square-1 jsonl progress"

run_expect 2 "$BIN" solve --puzzle skewb "R U" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 2 and 'not implemented yet' in d['error'], d
PY
pass "planned puzzle exits 2"

run_expect 2 "$BIN" solve --puzzle nxn --size 1 "R U" --json --progress none
grep -q 'at least 2' "$TMP/last.out" || fail "NxN size minimum message"
pass "NxN size < 2 rejected"

run_expect 2 "$BIN" solve --puzzle 3x3 --size 4 "R U" --json --progress none
grep -q 'conflicts' "$TMP/last.out" || fail "3x3 conflicting size message"
pass "3x3 conflicting size rejected"

run_expect 2 "$BIN" solve --puzzle sq1 --size 3 "$SQ1_SCRAMBLE" --json --progress none
grep -q 'does not take --size' "$TMP/last.out" || fail "sq1 size rejection message"
pass "Square-1 rejects --size"

run_expect 0 "$BIN" solve --state "$FACELETS" --json --progress none --cache-dir "$CACHE"
cp "$TMP/last.out" "$TMP/cube3_state.json"
check_result "$TMP/cube3_state.json" cfop true
pass "3x3 --state canonical solve JSON"

run_expect 3 "$BIN" validate --state "R U" --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['valid'] is False and 'canonical' in d['error'], d
PY
pass "3x3 non-canonical --state exit 3"

# --- cube family CLI ---
run_expect 0 "$BIN" solve --puzzle 2x2 "R U R' F2" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['exitCode'] == 0 and d['puzzle'] == '2x2' and d['size'] == 2, d
assert d['method'] == 'optimal' and d['methodName'] == 'Optimal' and d['beta'] is False, d
assert d['verified'] is True and d['solved'] is True and d['complete'] is True, d
assert d['plan'] == ['optimal'], d
assert len(d['stages']) == 1 and d['stages'][0]['id'] == 'optimal', d
assert len(d['inputState']) == 24 and d['moveCount'] == len(d['solution'].split()), d
assert d['moveCount'] == len(d['stages'][0]['moves']), d
assert d['solution'] and d['htm'] > 0 and d['qtm'] >= d['htm'], d
PY
pass "2x2 optimal solve JSON"

run_expect 0 "$BIN" solve --puzzle 2x2 --method ortega --stop-after oll "R U F2 R' U' F" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['verified'] is True and d['complete'] is False, d
assert d['solved'] is False and d['stopAfter'] == 'oll', d
assert d['plan'] == ['face', 'oll'], d
assert [s['id'] for s in d['stages']] == ['face', 'oll'], d
PY
pass "2x2 Ortega stop-after oll partial"

run_expect 0 "$BIN" solve --puzzle 2x2 --method lbl --single-stage first_layer "R U F2 R' U' F" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['verified'] is True and d['complete'] is False, d
assert d['solved'] is False and d['singleStage'] == 'first_layer', d
assert d['plan'] == ['first_layer'], d
assert [s['id'] for s in d['stages']] == ['first_layer'], d
PY
pass "2x2 LBL single-stage solve"

run_expect 2 "$BIN" solve --puzzle 2x2 --method ortega --single-stage pbl "R U F2 R' U' F" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 2 and 'precondition' in d['error'], d
PY
pass "2x2 single-stage precondition exit 2"

run_expect 0 "$BIN" solve --puzzle 2x2 --method optimal --metric qtm "R U2 F' R2 U" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['verified'] is True and d['solved'] is True, d
assert d['qtm'] > d['htm'], d
assert d['stages'][0]['qtm'] == d['qtm'], d
PY
pass "2x2 optimal QTM metric"

run_expect 2 "$BIN" solve --puzzle 2x2 --method ortega --metric qtm "R U" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 2 and 'metric' in d['error'], d
PY
pass "2x2 unsupported method option rejected"

run_expect 0 "$BIN" solve --puzzle 4x4 "R U 2R F2" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['puzzle'] == '4x4' and d['size'] == 4, d
assert d['method'] == 'reduction' and d['beta'] is False, d
assert d['verified'] is True and d['solved'] is True and d['complete'] is True, d
assert d['plan'] == ['centers', 'edge_pairing', 'three_by_three'], d
assert [s['id'] for s in d['stages']] == d['plan'], d
assert len(d['inputState']) == 96, d
assert d['stages'][0]['name'] == 'Centres', d
PY
pass "4x4 reduction solve JSON"

run_expect 0 "$BIN" solve --puzzle 4x4 --method yau "R U 2R F2" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['method'] == 'yau' and d['beta'] is True, d
assert d['verified'] is True and d['solved'] is True and d['complete'] is True, d
assert d['plan'] == ['first_centers', 'cross_edges', 'remaining_centers', 'edge_pairing', 'three_by_three'], d
PY
pass "4x4 Yau beta solve JSON"

run_expect 0 "$BIN" solve --puzzle nxn --size 5 "R U 2R F2" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['puzzle'] == 'nxn' and d['size'] == 5, d
assert d['method'] == 'reduction' and d['beta'] is False, d
assert d['verified'] is True and d['solved'] is True and d['complete'] is True, d
assert d['plan'] == ['centers', 'edge_pairing', 'reduce_to_3x3'], d
assert len(d['inputState']) == 150, d
PY
pass "nxn --size 5 reduction solve JSON"

run_expect 0 "$BIN" solve --puzzle nxn --size=2 "R U R' F2" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['size'] == 2 and d['verified'] is True and d['solved'] is True, d
assert d['complete'] is True and len(d['inputState']) == 24, d
PY
pass "nxn --size=2 delegation"

run_expect 0 "$BIN" solve --puzzle 5x5 --method beginner "R U 2R F2" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['puzzle'] == 'nxn' and d['size'] == 5, d
assert d['method'] == 'beginner' and d['beta'] is False, d
assert d['plan'] == ['centers', 'edge_pairing', 'three_by_three'], d
assert d['verified'] is True and d['solved'] is True and d['complete'] is True, d
PY
pass "5x5 alias beginner solve"

run_expect 0 "$BIN" solve --puzzle nxn --size 5 --method yau "R U 2R F2" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['method'] == 'yau' and d['beta'] is True, d
assert d['verified'] is True and d['solved'] is True, d
assert len(d['stages']) == 5, d
PY
pass "nxn Yau beta solve JSON"

run_expect 0 "$BIN" solve --puzzle nxn --size 6 "R U 2R F2" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['size'] == 6 and d['verified'] is True and d['solved'] is True, d
assert len(d['inputState']) == 216, d
PY
pass "nxn --size 6 solve JSON"

run_expect 4 "$BIN" solve --puzzle 4x4 --parity false "R U 2R F2" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 4 and 'parity handling is disabled' in d['error'], d
PY
pass "4x4 --parity false rejects odd wing parity"

run_expect 0 "$BIN" solve --puzzle 4x4 --parity false "R U F2" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['verified'] is True and d['solved'] is True, d
PY
pass "4x4 --parity false solves even parity"

run_expect 4 "$BIN" solve --puzzle nxn --size 5 --method reduction --parity false "R U 2R F2" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 4 and 'parity handling is disabled' in d['error'], d
PY
pass "nxn --parity false rejects odd wing parity"

run_expect 3 "$BIN" solve --puzzle 2x2 --state "R U" --json --progress none
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['exitCode'] == 3 and 'canonical' in d['error'], d
PY
pass "2x2 non-canonical --state exit 3"

run_expect 0 "$BIN" validate --puzzle 2x2 "R U R' F2" --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['valid'] is True and d['puzzle'] == '2x2' and d['size'] == 2, d
assert len(d['state']) == 24, d
PY
pass "2x2 validate scramble JSON"

run_expect 0 "$BIN" validate --puzzle 2x2 --state "UUUURRRRFFFFDDDDLLLLBBBB" --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['valid'] is True and d['state'] == 'UUUURRRRFFFFDDDDLLLLBBBB', d
PY
pass "2x2 validate solved canonical state JSON"

NXN_SOLVED5="$(python3 -c "print('U'*25+'R'*25+'F'*25+'D'*25+'L'*25+'B'*25)")"
run_expect 0 "$BIN" validate --puzzle nxn --size 5 --state "$NXN_SOLVED5" --json
python3 - "$TMP/last.out" "$NXN_SOLVED5" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is True and d['valid'] is True and d['puzzle'] == 'nxn' and d['size'] == 5, d
assert len(d['state']) == 150 and d['state'] == sys.argv[2], d
PY
pass "nxn validate canonical state JSON"

run_expect 3 "$BIN" validate --puzzle nxn --size 5 --state "R U" --json
python3 - "$TMP/last.out" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d['ok'] is False and d['valid'] is False and d['puzzle'] == 'nxn' and d['size'] == 5, d
PY
pass "nxn validate invalid state JSON"

run_expect 2 "$BIN" solve --puzzle 4x4 --size 2 "R U" --json --progress none
grep -q 'conflicts' "$TMP/last.out" || fail "4x4 conflicting size message"
pass "4x4 conflicting size rejected"

run_expect 0 "$BIN" solve --puzzle nxn --size 5 "R U 2R F2" --progress none
grep -q 'Puzzle: NxNxN (nxn) | size: 5x5x5' "$TMP/last.out" || fail "nxn human size line"
grep -q 'Plan: centers -> edge_pairing -> reduce_to_3x3' "$TMP/last.out" || fail "nxn human plan"
pass "nxn human size and plan output"

run_expect 0 "$BIN" solve --puzzle 4x4 --method yau "R U 2R F2" --progress none
grep -q 'Method: Yau (beta)' "$TMP/last.out" || fail "yau human beta label"
pass "4x4 Yau human beta label"

echo "CLI tests passed ($PASS checks)."
