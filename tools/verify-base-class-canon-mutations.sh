#!/usr/bin/env bash
# 突变验证：摘掉本批的判据 ⇒ 对应单测/集成用例必须变红（红线 ⑦）
#
# 本批的判据（限定名换算 canonicalQualifiedName：相对写法 → 登记名）：
#   m1 换算退化为恒等（直接 return spelled）
#      ⇒ 基类域四类相对写法全灭（BaseClassCanon ①②③④ + 集成 52 编译失败）
#        + 表达式域相对限定名（QualifiedNameNsChain ①② + 集成 55 编译失败）
#   m2 第二步只拼【当前命名空间整串】，不逐级外溯
#      ⇒ 只有"再外一层"才能拼对的那种写法变红：`a::b` 内写 `b::C`
#        （单测 ① + 集成 55 里 D 的基类 `b::C`）；`inner::B` 仍绿（当前那档就够）
#   m3 去掉【存在性守卫】：算得出名字就返回，不看它真的存在
#      ⇒ 诊断里的名字从源码写法变成换算值（单测 ⑤⑥ + 集成 56 文案不再含
#        `NoSuch::Q::sv`）：用户写的东西在诊断里消失了，根因被换算藏起来
#   m4 第二步整段退场（等价于 B75 修前的第②步缺失）
#      ⇒ 首段是命名空间的相对写法全灭：BaseClassCanon ④（`inner::B`）
#        + QualifiedNameNsChain ② + 集成 52/55
#
# 用法：./tools/verify-base-class-canon-mutations.sh
#
# ★ 还原用 cp 备份（项目铁律：严禁 git checkout 未提交文件，B34 批次教训）。
set -u
cd "$(dirname "$0")/.."

SEMA=src/sema/semantic_analyzer.cpp
BAK=/tmp/bcc_mut_sema.cpp
cp "$SEMA" "$BAK"
trap 'cp "$BAK" "$SEMA"' EXIT

UNIT_TESTS=(
  "BaseClassCanon.NestedClassBaseResolvesToRegisteredName:基类域① 类内相对基类"
  "BaseClassCanon.NamespaceMemberBaseUsesNamespacePrefix:基类域② 命名空间内裸名"
  "BaseClassCanon.EnclosingNamespaceBaseIsFound:基类域③ 跨层命名空间裸名"
  "BaseClassCanon.QualifiedRelativeBaseUsesNamespacePrefix:基类域④ 命名空间内带段相对名"
  "BaseClassCanon.BareBaseFromOutsideNamespaceStillRejected:基类域⑤ 类外裸名仍拒收"
  "BaseClassCanon.MissingBaseKeepsSourceSpellingInDiagnostic:基类域⑦ 换算失败保留源码写法"
  "QualifiedNameNsChain.NestedNamespaceSelfNameBase:表达式域① a::b 内写 b::C"
  "QualifiedNameNsChain.StaticMemberViaRelativeNamespacePath:表达式域② 相对路径取静态成员"
  "QualifiedNameNsChain.RelativeTypeNameInDeclaration:表达式域④ 相对类型名声明"
  "QualifiedNameNsChain.MissingNameKeepsSourceSpelling:表达式域⑤ 补不出时保留原拼写"
  "QualifiedNameNsChain.MissingRelativeBaseKeepsSourceSpelling:表达式域⑥ 相对基类名缺失"
)

run_unit() {
  local desc="$1"
  cmake --build build-linux -j6 --target unit_tests > /tmp/bcc_build.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获"
    grep -E "error:" /tmp/bcc_build.log | head -3 | sed 's/^/        /'
    return 0
  fi
  local caught=0
  for entry in "${UNIT_TESTS[@]}"; do
    local name="${entry%%:*}" label="${entry#*:}"
    local out
    out=$(./build-linux/unit_tests --gtest_filter="$name" 2>&1)
    if echo "$out" | grep -qE "\[  FAILED  \]"; then
      echo "   ✅ $desc ⇒ 单测变红：$label"
      caught=1
    fi
  done
  [ "$caught" = "1" ] || echo "   ★ 单测侧全部仍绿（应变红却绿了）: $desc"
}

# 集成侧：52 必须编译 rc=0 且【运行】rc=26；53 必须 rc=1 且诊断含 not found；
#   54 必须 rc=1 且诊断里是源码写法 NoSuch（不是 ns::NoSuch）；
#   55 必须编译 rc=0 且【运行】rc=25；56 必须 rc=1 且诊断含 `NoSuch::Q::sv`。
run_integration() {
  local desc="$1"
  ./build-linux/minicc tests/lang/test_basics_52_base_class_canon.cpp \
      -o /tmp/bcc52.bin > /tmp/bcc52.log 2>&1; local p52=$?
  local r52="-"
  if [ "$p52" = "0" ]; then /tmp/bcc52.bin > /dev/null 2>&1; r52=$?; fi
  ./build-linux/minicc tests/lang/test_basics_53_base_class_relative_error.cpp \
      -o /tmp/bcc53.bin > /tmp/bcc53.log 2>&1; local n53=$?
  ./build-linux/minicc tests/lang/test_basics_54_base_class_missing_error.cpp \
      -o /tmp/bcc54.bin > /tmp/bcc54.log 2>&1; local n54=$?
  ./build-linux/minicc tests/lang/test_basics_55_ns_chain_qualified.cpp \
      -o /tmp/bcc55.bin > /tmp/bcc55.log 2>&1; local p55=$?
  local r55="-"
  if [ "$p55" = "0" ]; then /tmp/bcc55.bin > /dev/null 2>&1; r55=$?; fi
  ./build-linux/minicc tests/lang/test_basics_56_ns_chain_missing_error.cpp \
      -o /tmp/bcc56.bin > /tmp/bcc56.log 2>&1; local n56=$?
  local clean=1
  [ "$p52" = "0" ] || clean=0
  [ "$r52" = "26" ] || clean=0
  # ★ 只认【诊断行】：负例头注释里写着期望文案，预处理器会把它当
  #   `[pp] [src-line] <SRC>…</SRC>` 打进日志（learn/67 的坑）。
  [ "$n53" = "1" ] || clean=0
  grep -qE "^\[ERROR\].*Base class 'B' not found" /tmp/bcc53.log || clean=0
  [ "$n54" = "1" ] || clean=0
  grep -qE "^\[ERROR\].*Base class 'NoSuch' not found" /tmp/bcc54.log || clean=0
  [ "$p55" = "0" ] || clean=0
  [ "$r55" = "25" ] || clean=0
  [ "$n56" = "1" ] || clean=0
  grep -qE "^\[ERROR\].*NoSuch::Q::sv" /tmp/bcc56.log || clean=0
  if [ "$clean" = "1" ]; then
    echo "   ★ 突变未被集成侧捕获（52=$p52/$r52 53=$n53 54=$n54 55=$p55/$r55 56=$n56 期望 0/26 1 1 0/25 1）: $desc"
  else
    echo "   ✅ $desc ⇒ 集成侧红（52=$p52/$r52 53=$n53 54=$n54 55=$p55/$r55 56=$n56）"
  fi
}

mutate() {
  python3 - "$1" <<'PY'
import sys
which = sys.argv[1]
SEMA = "src/sema/semantic_analyzer.cpp"

def patch(old, new, expect=1):
    s = open(SEMA).read()
    if s.count(old) != expect:
        raise SystemExit("mutation %s: anchor count = %d (expect %d)" % (which, s.count(old), expect))
    open(SEMA, "w").write(s.replace(old, new))

STEP1 = """    const std::string viaClass = registeredClassName(spelled);
    if (m_classDecls.count(viaClass)) return viaClass;"""

STEP2 = """    std::string scope = m_currentNamespace;
    while (true) {
        const std::string candidate = scope.empty() ? spelled : scope + "::" + spelled;
        if (m_classDecls.count(candidate)) return candidate;
        if (scope.empty()) break;
        const size_t sep = scope.rfind("::");
        scope = (sep == std::string::npos) ? std::string() : scope.substr(0, sep);
    }"""

if which == "m1":       # 换算退化为恒等
    patch(STEP1, "    return spelled;   // MUTATION m1: 不做任何换算\n" + STEP1)
elif which == "m2":     # 第二步只拼当前命名空间整串，不逐级外溯
    patch(STEP2, """    if (!m_currentNamespace.empty()) {   // MUTATION m2: 只试当前那一档
        const std::string candidate = m_currentNamespace + "::" + spelled;
        if (m_classDecls.count(candidate)) return candidate;
    }""")
elif which == "m3":     # 去掉存在性守卫：算得出名字就返回，不看它真的存在
    patch(STEP2, """    // MUTATION m3: 不看存在性，算得出名字就返回 —— 诊断会指向用户没写过的名字
    if (!m_currentNamespace.empty()) return m_currentNamespace + "::" + spelled;""")
elif which == "m4":     # 第二步整段退场（= B75 修前的第②步缺失）
    patch(STEP2, "    // MUTATION m4: 命名空间链那一档整段退场")
else:
    raise SystemExit("unknown mutation " + which)
PY
}

echo "════ 突变验证：限定名换算（4 条判据）════"
for m in m1 m2 m3 m4; do
  cp "$BAK" "$SEMA"
  mutate "$m"
  cmake --build build-linux -j6 --target minicc > /tmp/bcc_build2.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获: $m"
    grep -E "error:" /tmp/bcc_build2.log | head -3 | sed 's/^/        /'
    continue
  fi
  case "$m" in
    m1) run_unit "m1 换算退化为恒等" ;;
    m2) run_unit "m2 只拼当前命名空间整串（不外溯）" ;;
    m3) run_unit "m3 去掉存在性守卫" ;;
    m4) run_unit "m4 命名空间链那一档整段退场" ;;
  esac
  run_integration "$m"
done
cp "$BAK" "$SEMA"
cmake --build build-linux -j6 --target minicc unit_tests > /dev/null 2>&1
echo "════ 已还原源文件 ════"
