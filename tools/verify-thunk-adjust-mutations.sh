#!/usr/bin/env bash
# 突变验证：摘掉本批的判据 ⇒ 对应单测/集成用例必须变红（红线 ⑦）
#
# 本批的判据（多继承 this 调整量的【单一来源】= BaseSubobject::offsetToTop）：
#   m1 thunk 用立即数但符号取反（addq $+|adjust|）
#      ⇒ 单测 ThunkAdjust① 红（断言 `addq  $-16` 不再成立）
#        + 集成 57 运行值变（this 被加反方向 ⇒ 读到野字段）
#   m2 Sema 的 offsetToTop 算错（-offset-8，模拟"两处各算一遍、其中一处漂了"）
#      ⇒ 单测 ThunkAdjust② 红（表头 -16 与 thunk -24 不再同值）
#        + 集成 57 运行值变
#   m3 次表头回退成"自己算 -(int)base.offset"，同时 Sema 的 offsetToTop 故意错
#      ⇒ 两处脱钩：表头对（-16）、thunk 错（-24）
#        ⇒ 单测 ThunkAdjust①② 红 + 集成 57 运行值变
#      ★ 这条正是本批要防的形态：**没人再读同一个值**，各自漂移也照样"编译通过"。
#
# 用法：./tools/verify-thunk-adjust-mutations.sh
#
# ★ 还原用 cp 备份（项目铁律：严禁 git checkout 未提交文件，B34 批次教训）。
set -u
cd "$(dirname "$0")/.."

SEMA=src/sema/semantic_analyzer.cpp
CODEGEN=src/codegen/codegen.cpp
BAK_SEMA=/tmp/tam_sema.cpp
BAK_CG=/tmp/tam_codegen.cpp
cp "$SEMA" "$BAK_SEMA"
cp "$CODEGEN" "$BAK_CG"
trap 'cp "$BAK_SEMA" "$SEMA"; cp "$BAK_CG" "$CODEGEN"' EXIT

UNIT_TESTS=(
  "ThunkAdjust.ThunkUsesImmediateNotVptrRead:① thunk 用立即数（不读 vptr）"
  "ThunkAdjust.SecondaryHeaderMatchesThunkImmediate:② 次表头与 thunk 立即数同源"
)

run_unit() {
  local desc="$1"
  cmake --build build-linux -j6 --target unit_tests > /tmp/tam_build.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获"
    grep -E "error:" /tmp/tam_build.log | head -3 | sed 's/^/        /'
    return 0
  fi
  local caught=0
  for entry in "${UNIT_TESTS[@]}"; do
    local name="${entry%%:*}" label="${entry#*:}"
    if ./build-linux/unit_tests --gtest_filter="$name" 2>&1 | grep -qE "\[  FAILED  \]"; then
      echo "   ✅ $desc ⇒ 单测变红：$label"
      caught=1
    fi
  done
  [ "$caught" = "1" ] || echo "   ★ 单测侧全部仍绿（应变红却绿了）: $desc"
}

# 集成侧：57 必须编译 rc=0 且【运行】rc=52（覆写函数读字段 ⇒ this 错位可观测）。
run_integration() {
  local desc="$1"
  ./build-linux/minicc tests/lang/test_basics_57_mi_thunk_adjust.cpp \
      -o /tmp/tam57.bin > /tmp/tam57.log 2>&1; local p=$?
  local r="-"
  if [ "$p" = "0" ]; then /tmp/tam57.bin > /dev/null 2>&1; r=$?; fi
  if [ "$p" = "0" ] && [ "$r" = "52" ]; then
    echo "   ★ 突变未被集成侧捕获（编译=$p 运行=$r，期望 0/52）: $desc"
  else
    echo "   ✅ $desc ⇒ 集成侧红（编译=$p 运行=$r，期望 0/52）"
  fi
}

mutate() {
  python3 - "$1" <<'PY'
import sys
which = sys.argv[1]
SEMA = "src/sema/semantic_analyzer.cpp"
CODEGEN = "src/codegen/codegen.cpp"

def patch(path, old, new):
    s = open(path).read()
    if s.count(old) != 1:
        raise SystemExit("mutation %s: anchor count = %d in %s" % (which, s.count(old), path))
    open(path, "w").write(s.replace(old, new))

THUNK_ADD = '''    emit(std::format("addq  ${}, %rdi           # this += offset-to-top（编译期常量），归顶到最派生对象",
        thunkAdjust));'''
OFFSET_TO_TOP = '''                sub.offsetToTop = -static_cast<int>(sub.offset);'''
HEADER_QUAD = '''        emitData(std::format("    .quad {}                   # offset-to-top = {}（次基类 '{}' 子对象偏移取反）",
            base.offsetToTop, base.offsetToTop, base.baseClassName));'''

if which == "m1":     # thunk 立即数符号取反
    patch(CODEGEN, THUNK_ADD, '''    emit(std::format("addq  ${}, %rdi           # MUTATION m1: 符号取反",
        -thunkAdjust));''')
elif which == "m2":   # 唯一计算点算错（-offset-8）
    patch(SEMA, OFFSET_TO_TOP, '''                sub.offsetToTop = -static_cast<int>(sub.offset) - 8;   // MUTATION m2''')
elif which == "m3":   # 两处脱钩：表头自己算（对），Sema 那份算错（thunk 错）
    patch(CODEGEN, HEADER_QUAD, '''        emitData(std::format("    .quad {}                   # MUTATION m3: 表头自己再算一遍",
            -(int)base.offset, -(int)base.offset, base.baseClassName));''')
    patch(SEMA, OFFSET_TO_TOP, '''                sub.offsetToTop = -static_cast<int>(sub.offset) - 8;   // MUTATION m3''')
else:
    raise SystemExit("unknown mutation " + which)
PY
}

echo "════ 突变验证：多继承 this 调整量单一来源（3 条判据）════"
for m in m1 m2 m3; do
  cp "$BAK_SEMA" "$SEMA"; cp "$BAK_CG" "$CODEGEN"
  mutate "$m"
  cmake --build build-linux -j6 --target minicc > /tmp/tam_build2.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获: $m"
    grep -E "error:" /tmp/tam_build2.log | head -3 | sed 's/^/        /'
    continue
  fi
  case "$m" in
    m1) run_unit "m1 thunk 立即数符号取反" ;;
    m2) run_unit "m2 唯一计算点算错（-offset-8）" ;;
    m3) run_unit "m3 表头与 thunk 两处脱钩" ;;
  esac
  run_integration "$m"
done
cp "$BAK_SEMA" "$SEMA"; cp "$BAK_CG" "$CODEGEN"
cmake --build build-linux -j6 --target minicc unit_tests > /dev/null 2>&1
echo "════ 已还原源文件 ════"
