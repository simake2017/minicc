#!/usr/bin/env bash
# 突变验证：摘掉本批的判据 ⇒ 对应单测/集成用例必须变红（红线 ⑦）
#
# 判据只剩一处实现：ParseScopeTable::canonical（src/sema/parse_scope.cpp）——
#   SemanticAnalyzer::canonicalQualifiedName 是它的适配器（起点层 + 失败保留原拼写）。
# 四条判据各突变一次：
#   m1 适配器退化为恒等（不做换算）
#      ⇒ 相对写法全灭：BaseClassCanon ①②③④ + QualifiedNameNsChain ①②④
#        + CanonicalScopeSource ①②③ + 集成 52/55 编译失败
#   m2 首段只试【当前那一层】，不逐级外溯
#      ⇒ 只有"再外一层才找得到"的写法变红：`a::b` 内写 `b::C`（`inner::B` 当前档够用，仍绿）
#   m3 末段【存在性守卫】退场：算得出名字就返回，不看它真的存在
#      ⇒ 诊断里的名字从源码写法变成换算值（单测 ⑤⑥ + 集成 54/56）：用户写的东西
#        在诊断里消失，根因被换算藏起来
#   m4 切段退化为按【单个 ':'】切（本批修掉的原始 bug）
#      ⇒ "b::C" 被切成 ["b","","C"]，中间空段当限定者 ⇒ 带段相对名全灭（单测 ①）
#
# 用法：./tools/verify-base-class-canon-mutations.sh
#
# ★ 还原用 cp 备份（项目铁律：严禁 git checkout 未提交文件，B34 批次教训）。
set -u
cd "$(dirname "$0")/.."

SEMA=src/sema/semantic_analyzer.cpp
SCOPE=src/sema/parse_scope.cpp
BAK_SEMA=/tmp/bcc_mut_sema.cpp
BAK_SCOPE=/tmp/bcc_mut_scope.cpp
cp "$SEMA" "$BAK_SEMA"
cp "$SCOPE" "$BAK_SCOPE"
trap 'cp "$BAK_SEMA" "$SEMA"; cp "$BAK_SCOPE" "$SCOPE"' EXIT

UNIT_TESTS=(
  "ParseScopeCanonical.DoubleColonIsSplitAsOneSeparator:表① 双冒号按整对切"
  "ParseScopeCanonical.FirstSegmentIsSearchedOutward:表② 首段逐级外溯"
  "ParseScopeCanonical.InnerScopeShadowsOuterForFirstSegment:表③ 内层遮蔽"
  "ParseScopeCanonical.LaterSegmentsDoNotOverflow:表④ 后续段不外溢"
  "ParseScopeCanonical.MissingNameYieldsEmptyNotFabricatedName:表⑤ 存在性守卫"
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
  "CanonicalScopeSource.NamespaceQualifiedFreeFunctionResolves:名字来源① 命名空间限定的自由函数"
  "CanonicalScopeSource.NamespaceQualifiedGlobalVariableResolves:名字来源② 命名空间限定的全局变量"
  "CanonicalScopeSource.CallFromClassMethodUsesClassAsStart:名字来源③ 起点是当前类"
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
#   55 必须编译 rc=0 且【运行】rc=25；56 必须 rc=1 且诊断含 `NoSuch::Q::sv`；
#   58 必须编译 rc=0 且【运行】rc=22（命名空间限定的自由函数 / 全局变量）；
#   59 必须 rc=1 且诊断里是【源码拼写】inner::NoSuch（不是换算值）。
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
  ./build-linux/minicc tests/lang/test_basics_58_ns_free_function.cpp \
      -o /tmp/bcc58.bin > /tmp/bcc58.log 2>&1; local p58=$?
  local r58="-"
  if [ "$p58" = "0" ]; then /tmp/bcc58.bin > /dev/null 2>&1; r58=$?; fi
  ./build-linux/minicc tests/lang/test_basics_59_ns_relative_missing_error.cpp \
      -o /tmp/bcc59.bin > /tmp/bcc59.log 2>&1; local n59=$?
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
  [ "$p58" = "0" ] || clean=0
  [ "$r58" = "22" ] || clean=0
  # ★ 59 钉的是【诊断里的名字】：换算失败要保留源码拼写 inner::NoSuch，
  #   不许变成 outer::inner::NoSuch（m3 的唯一集成观测点）。
  [ "$n59" = "1" ] || clean=0
  grep -qE "^\[ERROR\].*Base class 'inner::NoSuch' not found" /tmp/bcc59.log || clean=0
  if [ "$clean" = "1" ]; then
    echo "   ★ 突变未被集成侧捕获（52=$p52/$r52 53=$n53 54=$n54 55=$p55/$r55 56=$n56 58=$p58/$r58 59=$n59 期望 0/26 1 1 0/25 1 0/22 1）: $desc"
  else
    echo "   ✅ $desc ⇒ 集成侧红（52=$p52/$r52 53=$n53 54=$n54 55=$p55/$r55 56=$n56 58=$p58/$r58 59=$n59）"
  fi
}

mutate() {
  python3 - "$1" <<'PY'
import sys
which = sys.argv[1]
SEMA  = "src/sema/semantic_analyzer.cpp"
SCOPE = "src/sema/parse_scope.cpp"

def patch(path, old, new, expect=1):
    s = open(path).read()
    if s.count(old) != expect:
        raise SystemExit("mutation %s: anchor count in %s = %d (expect %d)"
                         % (which, path, s.count(old), expect))
    open(path, "w").write(s.replace(old, new))

# m1 的锚点：适配器里"换算后返回"那两行
ADAPTER = """    const std::string resolved = m_parseScopes.canonical(spelled, start);
    if (!resolved.empty()) return resolved;"""

# m2 的锚点：起点层链建好之后（含前导 "::" 的压缩）
LAYERS = """    if (globalQualified) layers.assign(1, std::string());"""

# m3 的锚点：末段存在性守卫
GUARD = """        if (!lookupInPath(path, segs.back())) return {};"""

# m4 的锚点：按整对 "::" 切段
SPLIT = """        if (c == ':') {
            if (!cur.empty()) { segs.push_back(cur); cur.clear(); }
        } else {
            cur.push_back(c);
        }"""

if which == "m1":       # 适配器退化为恒等
    patch(SEMA, ADAPTER, "    (void)start;   // MUTATION m1: 不做任何换算\n    return spelled;")
elif which == "m2":     # 首段只试当前那一层，不逐级外溯
    patch(SCOPE, LAYERS, """    if (globalQualified) layers.assign(1, std::string());
    layers.erase(layers.begin() + 1, layers.end());   // MUTATION m2: 不外溯""")
elif which == "m3":     # 末段存在性守卫退场
    patch(SCOPE, GUARD, "        // MUTATION m3: 不看存在性，算得出名字就返回")
elif which == "m4":     # 切段退化为按单个 ':' 切
    patch(SCOPE, SPLIT, """        if (c == ':') {   // MUTATION m4: 单个 ':' 就切
            segs.push_back(cur); cur.clear();
        } else {
            cur.push_back(c);
        }""")
else:
    raise SystemExit("unknown mutation " + which)
PY
}

echo "════ 突变验证：限定名换算（4 条判据，判据在 ParseScopeTable::canonical）════"
for m in m1 m2 m3 m4; do
  cp "$BAK_SEMA" "$SEMA"
  cp "$BAK_SCOPE" "$SCOPE"
  mutate "$m"
  cmake --build build-linux -j6 --target minicc > /tmp/bcc_build2.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获: $m"
    grep -E "error:" /tmp/bcc_build2.log | head -3 | sed 's/^/        /'
    continue
  fi
  case "$m" in
    m1) run_unit "m1 适配器退化为恒等" ;;
    m2) run_unit "m2 首段只试当前层（不外溯）" ;;
    m3) run_unit "m3 末段存在性守卫退场" ;;
    m4) run_unit "m4 切段退化为按单个 ':'" ;;
  esac
  run_integration "$m"
done
cp "$BAK_SEMA" "$SEMA"
cp "$BAK_SCOPE" "$SCOPE"
cmake --build build-linux -j6 --target minicc unit_tests > /dev/null 2>&1
echo "════ 已还原源文件 ════"
