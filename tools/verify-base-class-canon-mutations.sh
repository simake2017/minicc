#!/usr/bin/env bash
# 突变验证：摘掉本批的判据 ⇒ 对应单测/集成用例必须变红（红线 ⑦）
#
# 本批的判据（基类名口径：源码写法 → 登记名）：
#   m1 canonicalBaseName 退化为恒等（两步换算都不做）
#      ⇒ 类内相对 / 命名空间内裸名 / 跨层裸名 / 带段相对四类全部
#        `Base class 'X' not found`（①~④ 变红，集成 52 编译失败）
#   m2 只去掉「当前命名空间前缀」那一步（保留 registeredClassName）
#      ⇒ ①②③ 仍绿（registeredClassName 的命名空间链答得了），
#        只有 ④ 带段相对名（inner::B，首段是命名空间不是类）变红
#   m3 去掉「查不到就原样返回」的守卫（算得出名字就返回，不看它是否真的存在）
#      ⇒ 诊断里的基类名从源码写法 `NoSuch` 变成换算值 `ns::NoSuch`（⑦ 变红）：
#        用户写的东西在诊断里消失了，根因被换算藏起来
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
  "BaseClassCanon.NestedClassBaseResolvesToRegisteredName:① 类内相对基类"
  "BaseClassCanon.NamespaceMemberBaseUsesNamespacePrefix:② 命名空间内裸名"
  "BaseClassCanon.EnclosingNamespaceBaseIsFound:③ 跨层命名空间裸名"
  "BaseClassCanon.QualifiedRelativeBaseUsesNamespacePrefix:④ 命名空间内带段相对名"
  "BaseClassCanon.BareBaseFromOutsideNamespaceStillRejected:⑤ 类外裸名仍拒收"
  "BaseClassCanon.MissingBaseKeepsSourceSpellingInDiagnostic:⑦ 换算失败保留源码写法"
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

# 集成侧：52 必须编译 rc=0 且【运行】rc=26；53 必须 rc=1 且诊断含 not found。
run_integration() {
  local desc="$1"
  ./build-linux/minicc tests/lang/test_basics_52_base_class_canon.cpp \
      -o /tmp/bcc52.bin > /tmp/bcc52.log 2>&1; local p52=$?
  local r52="-"
  if [ "$p52" = "0" ]; then /tmp/bcc52.bin > /dev/null 2>&1; r52=$?; fi
  ./build-linux/minicc tests/lang/test_basics_53_base_class_relative_error.cpp \
      -o /tmp/bcc53.bin > /tmp/bcc53.log 2>&1; local n53=$?
  local clean=1
  [ "$p52" = "0" ] || clean=0
  [ "$r52" = "26" ] || clean=0
  # ★ 只认【诊断行】：负例头注释里写着期望文案，预处理器会把它当
  #   `[pp] [src-line] <SRC>…</SRC>` 打进日志（learn/67 的坑）。
  [ "$n53" = "1" ] || clean=0
  grep -qE "^\[ERROR\].*Base class 'B' not found" /tmp/bcc53.log || clean=0
  ./build-linux/minicc tests/lang/test_basics_54_base_class_missing_error.cpp \
      -o /tmp/bcc54.bin > /tmp/bcc54.log 2>&1; local n54=$?
  [ "$n54" = "1" ] || clean=0
  # ★ 名字必须是【源码写法】NoSuch，不能是换算出来的 ns::NoSuch
  grep -qE "^\[ERROR\].*Base class 'NoSuch' not found" /tmp/bcc54.log || clean=0
  if [ "$clean" = "1" ]; then
    echo "   ★ 突变未被集成侧捕获（52 编译=$p52 运行=$r52 / 53 rc=$n53 / 54 rc=$n54）: $desc"
  else
    echo "   ✅ $desc ⇒ 集成侧红（52 编译=$p52 运行=$r52 期望 0,26 / 53 rc=$n53 / 54 rc=$n54 期望 1,1）"
  fi
}

mutate() {
  python3 - "$1" <<'PY'
import sys
which = sys.argv[1]
SEMA = "src/sema/semantic_analyzer.cpp"

def patch(old, new):
    s = open(SEMA).read()
    if s.count(old) != 1:
        raise SystemExit("mutation %s: anchor count = %d" % (which, s.count(old)))
    open(SEMA, "w").write(s.replace(old, new))

if which == "m1":       # 换算退化为恒等
    patch("""    const std::string viaClass = registeredClassName(spelled);
    if (m_classDecls.count(viaClass)) return viaClass;""",
"""    return spelled;   // MUTATION m1: 不做任何换算
    const std::string viaClass = registeredClassName(spelled);
    if (m_classDecls.count(viaClass)) return viaClass;""")
elif which == "m2":     # 去掉「当前命名空间前缀」这一步
    patch("""    if (!m_currentNamespace.empty()) {
        const std::string viaNs = m_currentNamespace + "::" + spelled;
        if (m_classDecls.count(viaNs)) return viaNs;
    }""",
"""    // MUTATION m2: 去掉命名空间前缀那一步""")
elif which == "m3":     # 去掉存在性守卫：算得出名字就返回，不看它真的存在
    patch("""    if (!m_currentNamespace.empty()) {
        const std::string viaNs = m_currentNamespace + "::" + spelled;
        if (m_classDecls.count(viaNs)) return viaNs;
    }
    // ③ 都不中 ⇒ 原样返回：类外裸名继承命名空间内的类是非法的，不能让换算把它放行。
    return spelled;""",
"""    // MUTATION m3: 不看存在性，算得出名字就返回 —— 诊断会指向用户没写过的名字
    if (!m_currentNamespace.empty()) return m_currentNamespace + "::" + spelled;
    return spelled;""")
else:
    raise SystemExit("unknown mutation " + which)
PY
}

echo "════ 突变验证：基类名口径（3 条判据）════"
for m in m1 m2 m3; do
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
    m2) run_unit "m2 去掉命名空间前缀这一步" ;;
    m3) run_unit "m3 查不到也硬拼名字" ;;
  esac
  run_integration "$m"
done
cp "$BAK" "$SEMA"
cmake --build build-linux -j6 --target minicc unit_tests > /dev/null 2>&1
echo "════ 已还原源文件 ════"
