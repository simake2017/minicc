#!/usr/bin/env bash
# 突变验证：摘掉本批的判据 ⇒ 对应单测/集成用例必须变红（红线 ⑦）
#
# 本批的判据（限定名口径：可见名 → 登记名）：
#   m1 registeredClassName 退化为恒等（不换算）
#      ⇒ 嵌套类的短拼写 `C::v` / `B::C::v` 全部查不到（①变红）
#      ⇒ 嵌套类限定写法的访问检查拿源码拼写去查声明表 ⇒ 查不到 ⇒ 静默放行（⑤变红）
#      ⇒ 集成 49 编译失败（rc 34 → 非 0）
#   m2 删掉「限定调用 → 类方法表」入口
#      ⇒ 限定调用退回名字表 `类::成员` 键，重载被覆盖（②③④变红），集成 49/50 红
#   m3 删掉「类内限定调用的隐式 this」
#      ⇒ `A::f()` 在类内也按"没有对象"拒收（④变红），集成 49 编译失败
#   m4 访问检查的声明类退回源码拼写
#      ⇒ 嵌套类限定写法的 private 判定静默放行（⑤变红）
#
# 用法：./tools/verify-qualified-name-canon-mutations.sh
#
# ★ 还原用 cp 备份（项目铁律：严禁 git checkout 未提交文件，B34 批次教训）。
set -u
cd "$(dirname "$0")/.."

SEMA=src/sema/semantic_analyzer.cpp
BAK=/tmp/qnc_mut_sema.cpp
cp "$SEMA" "$BAK"
trap 'cp "$BAK" "$SEMA"' EXIT

UNIT_TESTS=(
  "QualifiedNameCanon.ThreeSpellingsResolveToSameField:① 三种拼写等价"
  "QualifiedNameCanon.QualifiedCallPicksOverloadByArity:② 限定调用按元数选重载"
  "QualifiedNameCanon.QualifiedCallInsideClassBindsImplicitThis:④ 类内限定调用隐式 this"
  "QualifiedNameCanon.NestedQualifierAccessUsesDeclarationClass:⑤ 访问检查取声明类"
  "QualifiedNameCanon.QualifiedCallBypassesDerivedHiding:⑦ 限定调用绕过派生类隐藏"
  "QualifiedNameCanon.QualifiedCallFromOutsideUsesClassTable:⑧ 类外限定调用走类方法表"
)

run_unit() {
  local desc="$1"
  cmake --build build-linux -j6 --target unit_tests > /tmp/qnc_build.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获"
    grep -E "error:" /tmp/qnc_build.log | head -3 | sed 's/^/        /'
    return 0
  fi
  local any_green=0
  for entry in "${UNIT_TESTS[@]}"; do
    local name="${entry%%:*}" label="${entry#*:}"
    local out
    out=$(./build-linux/unit_tests --gtest_filter="$name" 2>&1)
    if echo "$out" | grep -qE "\[  FAILED  \]"; then
      echo "   ✅ $desc ⇒ 单测变红：$label"
    else
      echo "   ·  单测仍绿：$label（本条突变不涉及该判据）"
      any_green=1
    fi
  done
  return 0
}

# 集成侧：49 必须编译 rc=0 且【运行】rc=44；50/51 必须 rc=1 且诊断含各自文案。
run_integration() {
  local desc="$1"
  ./build-linux/minicc tests/lang/test_basics_49_qualified_name_canon.cpp \
      -o /tmp/qnc49.bin > /tmp/qnc49.log 2>&1; local p49=$?
  local r49="-"
  if [ "$p49" = "0" ]; then /tmp/qnc49.bin > /dev/null 2>&1; r49=$?; fi
  ./build-linux/minicc tests/lang/test_basics_50_qualified_call_no_object_error.cpp \
      -o /tmp/qnc50.bin > /tmp/qnc50.log 2>&1; local n50=$?
  ./build-linux/minicc tests/lang/test_basics_51_nested_qualified_access_error.cpp \
      -o /tmp/qnc51.bin > /tmp/qnc51.log 2>&1; local n51=$?
  local clean=1
  [ "$p49" = "0" ] || clean=0
  [ "$r49" = "44" ] || clean=0
  [ "$n50" = "1" ] || clean=0
  # ★ 只认【诊断行】：负例的头注释里原样写着期望文案，预处理器会把它当
  #   `[pp] [src-line] <SRC>…</SRC>` 打进日志 —— 不过滤就会把注释命中当成通过。
  grep -qE "^\[ERROR\].*call to non-static member function without an object argument" \
      /tmp/qnc50.log || clean=0
  [ "$n51" = "1" ] || clean=0
  grep -qE "^\[ERROR\].*'v' is a private member of 'A::B::C'" /tmp/qnc51.log || clean=0
  if [ "$clean" = "1" ]; then
    echo "   ★ 突变未被集成侧捕获（49 编译=$p49 运行=$r49 / 50 rc=$n50 / 51 rc=$n51）: $desc"
  else
    echo "   ✅ $desc ⇒ 集成侧红（49 编译=$p49 运行=$r49 期望 0,44 / 50 rc=$n50 期望 1 / 51 rc=$n51 期望 1）"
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
    patch("""    std::string result;              // 已解析出的登记名；空 ⇒ 还没解析出类""",
"""    return qualifier;                // MUTATION m1: 不换算，源码拼写直接当登记名
    std::string result;              // 已解析出的登记名；空 ⇒ 还没解析出类""")
elif which == "m2":     # 删掉限定调用入口
    patch("""    } else if (calleeVar && !callQualifierClass.empty()) {
        memberCallClass = callQualifierClass;
        qualifiedCall   = true;""",
"""    } else if (false) {   // MUTATION m2: 限定调用不进类方法表
        memberCallClass = callQualifierClass;
        qualifiedCall   = true;""")
elif which == "m3":     # 删掉类内限定调用的隐式 this
    patch("""                        } else if (!qualifiedCall
                                   || (!m_currentClassName.empty()
                                       && isClassOrBaseOf(m_currentClassName, memberCallClass))) {""",
"""                        } else if (!qualifiedCall) {   // MUTATION m3: 限定调用一律无 this""")
elif which == "m4":     # 访问检查退回源码拼写
    patch("""            checkMemberAccess(f->sourceClass.empty() ? qualifierCls : f->sourceClass,""",
"""            checkMemberAccess(f->sourceClass.empty() ? qualifier : f->sourceClass,""")
else:
    raise SystemExit("unknown mutation " + which)
PY
}

echo "════ 突变验证：限定名口径（4 条判据）════"
for m in m1 m2 m3 m4; do
  cp "$BAK" "$SEMA"
  mutate "$m"
  cmake --build build-linux -j6 --target minicc > /tmp/qnc_build2.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获: $m"
    grep -E "error:" /tmp/qnc_build2.log | head -3 | sed 's/^/        /'
    continue
  fi
  case "$m" in
    m1) run_unit "m1 换算退化为恒等" ;;
    m2) run_unit "m2 删掉限定调用入口" ;;
    m3) run_unit "m3 删掉类内限定调用的隐式 this" ;;
    m4) run_unit "m4 访问检查退回源码拼写" ;;
  esac
  run_integration "$m"
done
cp "$BAK" "$SEMA"
cmake --build build-linux -j6 --target minicc unit_tests > /dev/null 2>&1
echo "════ 已还原源文件 ════"
