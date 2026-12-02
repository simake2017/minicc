#!/usr/bin/env bash
# 突变验证：摘掉本批的判据 ⇒ 对应单测/集成用例必须变红（红线 ⑦）
#
# 本批的判据（BUGS.md B69 —— 构造函数身份由【节点类型】承载，不按名字认）：
#   m1 删掉 parser 的 [class.ctor]/1 检查
#      ⇒ `struct T { int T(); };` 退回"被当成普通方法、诊断落在链接期"
#   m2 判据恒真（任何成员函数都报错）
#      ⇒ 合法的 `A clone();` 被误杀
#
# 用法：./tools/verify-ctor-decl-mutations.sh
#
# ★ 还原用 cp 备份（项目铁律：严禁 git checkout 未提交文件，B34 批次教训）。
set -u
cd "$(dirname "$0")/.."

PARSER=src/parse/parser.cpp
SEMA=src/sema/semantic_analyzer.cpp
BAK_PARSER=/tmp/ctor_mut_parser.cpp
BAK_SEMA=/tmp/ctor_mut_sema.cpp
cp "$PARSER" "$BAK_PARSER"
cp "$SEMA" "$BAK_SEMA"

restore() {
  cp "$BAK_PARSER" "$PARSER"
  cp "$BAK_SEMA" "$SEMA"
}
trap restore EXIT

run_unit() {
  local desc="$1"
  cmake --build build-linux -j6 --target unit_tests > /tmp/ctor_mut_build.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获"
    grep -E "error" /tmp/ctor_mut_build.log | head -3 | sed 's/^/        /'
    return 0
  fi
  local out
  out=$(./build-linux/unit_tests --gtest_filter='CtorDecl.*' 2>&1)
  if echo "$out" | grep -qE "\[  FAILED  \]"; then
    echo "   ✅ $desc ⇒ 对应单测变红（已捕获）"
    echo "$out" | grep -E "^\[  FAILED  \]" | head -3 | sed 's/^/        /'
  else
    echo "   ★ 突变未被捕获（应变红却绿了）: $desc"
    echo "$out" | tail -3 | sed 's/^/        /'
  fi
}

# 集成侧：负例 45 的诊断必须仍是 "[Parse Error] ... constructor cannot have a
# return type"（★ 不能只看 rc —— 删掉检查后 rc 仍是 1，只是变成了链接期失败），
# 且正例 40 必须仍 rc=0。
run_integration() {
  local desc="$1"
  ./build-linux/minicc tests/lang/test_basics_45_ctor_return_type_error.cpp \
      -o /tmp/ctor_neg.bin > /tmp/ctor_neg.log 2>&1
  local nrc=$?
  ./build-linux/minicc tests/lang/test_basics_40_access_control.cpp \
      -o /tmp/ctor_pos.bin > /tmp/ctor_pos.log 2>&1
  local prc=$?
  local clean=1
  [ "$nrc" = "1" ] || clean=0
  grep -q "constructor cannot have a return type" /tmp/ctor_neg.log || clean=0
  grep -q "Parse Error" /tmp/ctor_neg.log || clean=0
  [ "$prc" = "0" ] || clean=0
  if [ "$clean" = "1" ]; then
    echo "   ★ 突变未被集成侧捕获（负例 rc=$nrc 诊断含文案 / 正例 rc=$prc）: $desc"
  else
    echo "   ✅ $desc ⇒ 集成侧红（负例 rc=$nrc / 诊断含 'constructor cannot have a return type' 已破坏 / 正例 rc=$prc）"
  fi
}

mutate() {
  python3 - "$1" <<'PY'
import sys
which = sys.argv[1]

def patch(path, old, new):
    s = open(path).read()
    if s.count(old) != 1:
        raise SystemExit("mutation %s: anchor count = %d (expected 1) in %s"
                         % (which, s.count(old), path))
    open(path, "w").write(s.replace(old, new))

PARSER = "src/parse/parser.cpp"

if which == "m1":       # 删掉 [class.ctor]/1 检查
    patch(PARSER,
"""    if (!ownerClass.empty() && decl->name == unqualifiedName(ownerClass)) {
        errorAt(nameToken, "constructor cannot have a return type");
    }""",
"""    // MUTATION m1: 删掉 [class.ctor]/1 检查""")
elif which == "m2":     # 判据恒真
    patch(PARSER,
"""    if (!ownerClass.empty() && decl->name == unqualifiedName(ownerClass)) {""",
"""    if (!ownerClass.empty()) {   // MUTATION m2: 判据恒真""")
else:
    raise SystemExit("unknown mutation " + which)
PY
}

echo "════ 突变验证：构造函数身份（2 条判据）════"
for m in m1 m2; do
  restore
  mutate "$m"
  cmake --build build-linux -j6 --target minicc > /tmp/ctor_mut_build2.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获: $m"
    grep -E "error" /tmp/ctor_mut_build2.log | head -3 | sed 's/^/        /'
    continue
  fi
  case "$m" in
    m1) run_unit "m1 删掉 [class.ctor]/1 检查" ;;
    m2) run_unit "m2 判据恒真" ;;
  esac
  run_integration "$m"
done
restore
cmake --build build-linux -j6 --target minicc unit_tests > /dev/null 2>&1
echo "════ 已还原源文件 ════"
