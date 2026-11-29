#!/usr/bin/env bash
# 突变验证：摘掉本批的判据 ⇒ 对应单测/集成用例必须变红（红线 ⑦）
#
# 本批的判据（ROADMAP §0.2 L2 第一步；BUGS.md B66 —— 隐式特殊成员）：
#   m1 平凡性判据恒真（isTriviallyCopyable 直接 return true）
#        ⇒ 用户写的拷贝构造又被逐字节复制绕过 ⇒ 静默算错
#   m2 不合成四个特殊成员（plans 循环直接跳过）⇒ 类没有拷贝构造/赋值可调
#   m3 合成函数体不展开逐成员复制（CodeGen 提前收尾）⇒ 复制成了空操作
#   m4 类成员不调它的拷贝构造（退化成位拷贝）⇒ 成员的拷贝语义被跳过
#   m5 赋值分流恒走逐字节（operator= 从不入选）⇒ 不可平凡复制类的赋值无调用
#   m6 用户手写的拷贝构造不打标 ⇒ Sema 认不出它，再合成一份同签名的
#
# 用法：./tools/verify-special-members-mutations.sh
#
# ★ 还原用 cp 备份（项目铁律：严禁 git checkout 未提交文件，B34 批次教训）。
set -u
cd "$(dirname "$0")/.."

SEMA=src/sema/semantic_analyzer.cpp
CODEGEN=src/codegen/codegen.cpp
BAK_DIR=/tmp/special_members_mut
mkdir -p "$BAK_DIR"
cp "$SEMA" "$BAK_DIR/semantic_analyzer.cpp"
cp "$CODEGEN" "$BAK_DIR/codegen.cpp"

restore() {
  cp "$BAK_DIR/semantic_analyzer.cpp" "$SEMA"
  cp "$BAK_DIR/codegen.cpp" "$CODEGEN"
}
trap restore EXIT

run_unit() {
  local desc="$1"; local filter="$2"
  cmake --build build-linux -j6 --target unit_tests > /tmp/sm_mut_build.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获: $desc"
    grep -E "error" /tmp/sm_mut_build.log | head -3 | sed 's/^/        /'
    return 0
  fi
  local out
  out=$(./build-linux/unit_tests --gtest_filter="$filter" 2>&1)
  if echo "$out" | grep -qE "\[  FAILED  \]"; then
    echo "   ✅ $desc ⇒ 对应单测变红（已捕获）"
    echo "$out" | grep -E "^\[  FAILED  \]" | head -3 | sed 's/^/        /'
  else
    echo "   ★ 突变未被捕获（应变红却绿了）: $desc"
    echo "$out" | tail -3 | sed 's/^/        /'
  fi
}

run_integration() {
  local desc="$1"; local src="$2"; local expect_rc="$3"
  ./build-linux/minicc "$src" -o /tmp/sm_mut_it.bin > /tmp/sm_mut_it.log 2>&1
  local crc=$?
  if [ $crc -ne 0 ]; then
    echo "   ✅ $desc ⇒ 编译期就红了（rc=$crc，已捕获）"
    return 0
  fi
  /tmp/sm_mut_it.bin > /dev/null 2>&1
  local rrc=$?
  if [ "$rrc" != "$expect_rc" ]; then
    echo "   ✅ $desc ⇒ 运行退出码 $rrc ≠ 期望 $expect_rc（已捕获）"
  else
    echo "   ★ 突变未被捕获（运行退出码仍是 $expect_rc）: $desc"
  fi
}

mutate() {
  python3 - "$1" <<'PY'
import sys
which = sys.argv[1]
SEMA = "src/sema/semantic_analyzer.cpp"
CODEGEN = "src/codegen/codegen.cpp"

def sub(path, old, new):
    s = open(path).read()
    if s.count(old) != 1:
        raise SystemExit("mutation anchor count = %d (expected 1) in %s" % (s.count(old), path))
    open(path, "w").write(s.replace(old, new))

if which == "m1":      # 平凡性判据恒真
    sub(SEMA,
        """bool SemanticAnalyzer::isTriviallyCopyable(const TypePtr& classType, int depth) {
    if (!classType) return true;""",
        """bool SemanticAnalyzer::isTriviallyCopyable(const TypePtr& classType, int depth) {
    return true;  // MUTATION m1: 判据恒真 ⇒ 一律按位复制
    if (!classType) return true;""")
elif which == "m2":    # 不合成四个特殊成员
    sub(SEMA,
        """    for (const auto& p : plans) {
        if (findSpecialMember(decl, p.kind)) continue;""",
        """    for (const auto& p : plans) {
        if (true) continue;  // MUTATION m2: 一个都不合成
        if (findSpecialMember(decl, p.kind)) continue;""")
elif which == "m3":    # 合成函数体不展开逐成员复制
    sub(CODEGEN,
        """    if (srcIt != m_localVars.end()) {
        emitMemberwiseCopyBody(m_currentClassType, thisIt->second, srcIt->second, 0);
    }""",
        """    // MUTATION m3: 不展开逐成员复制（函数体成了空操作）""")
elif which == "m4":    # 类成员不调它的拷贝构造
    sub(CODEGEN,
        """            auto ctorIt = m_copyCtorSymbol.find(ft->name);
            if (ctorIt != m_copyCtorSymbol.end()) {""",
        """            auto ctorIt = m_copyCtorSymbol.find(ft->name);
            if (false) {  // MUTATION m4: 类成员退化成位拷贝""")
elif which == "m5":    # 赋值分流恒走逐字节
    sub(SEMA,
        """        FuncDeclPtr op;
        if (!isTriviallyCopyable(cls)) {""",
        """        FuncDeclPtr op;
        if (false) {  // MUTATION m5: 赋值永远逐字节""")
elif which == "m6":    # 用户手写的拷贝构造不打标
    sub(SEMA,
        """        m->specialKind = isRval ? SpecialMemberKind::MoveCtor : SpecialMemberKind::CopyCtor;""",
        """        // MUTATION m6: 用户写的拷贝构造不打标（Sema 认不出它）""")
else:
    raise SystemExit("unknown mutation " + which)
PY
}

echo "════ 突变验证：隐式特殊成员（6 条判据）════"
for m in m1 m2 m3 m4 m5 m6; do
  restore
  mutate "$m"
  cmake --build build-linux -j6 --target minicc > /tmp/sm_mut_build.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获: $m"
    grep -E "error" /tmp/sm_mut_build.log | head -3 | sed 's/^/        /'
    continue
  fi
  case "$m" in
    m1) run_unit "m1 平凡性判据恒真" 'SpecialMembers.*' ;;
    m2) run_unit "m2 不合成四个特殊成员" 'SpecialMembers.*' ;;
    m3) run_unit "m3 合成函数体不展开复制" 'SpecialMembers.*' ;;
    m4) run_unit "m4 类成员退化成位拷贝" 'SpecialMembers.*' ;;
    m5) run_unit "m5 赋值恒逐字节" 'SpecialMembers.*' ;;
    m6) run_unit "m6 用户拷贝构造不打标" 'SpecialMembers.*' ;;
  esac
  # 集成侧：m1/m2/m3/m4/m6 会直接让运行退出码 ≠ 0 或编译失败。
  # ★ m5 在集成侧【不可观测】：用户写的 operator= 还没有语法（M0 运算符重载），
  #   合成出来的拷贝赋值本身就是逐字节复制 ⇒ "走调用"与"就地复制"结果同值。
  #   所以 m5 只由单测钉住（断言汇编里出现 callq），这是判据能落到的最深处。
  if [ "$m" != "m5" ]; then
    run_integration "$m（集成侧）" tests/lang/test_basics_40_special_members.cpp 0
  fi
done
restore
cmake --build build-linux -j6 --target minicc > /dev/null 2>&1
echo "════ 已还原源文件 ════"
