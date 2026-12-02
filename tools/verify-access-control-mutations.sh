#!/usr/bin/env bash
# 突变验证：摘掉本批的判据 ⇒ 对应单测/集成用例必须变红（红线 ⑦）
#
# 本批的判据（ROADMAP §0.1 批 0-13；BUGS.md B67 —— 访问控制）：
#   m1 判据恒放行（checkMemberAccess 开头 return）      ⇒ 类外取 private 全放行
#   m2 删「同类放行」                                  ⇒ 类的成员函数编不过自己
#   m3 删「嵌套类前缀」规则                            ⇒ 嵌套类取 enclosing 的 private 被拦
#   m4 删「protected + 派生」规则                      ⇒ 派生类取基类 protected 被拦
#   m5 删 inferVar 的限定名检查                        ⇒ `A::s` 换个写法就绕过去
#   m6 删 inferCall ④ 的检查                           ⇒ `A::sm()` 走函数表绕过去
#   m7 parser 不采集 StaticDataMember::access          ⇒ static 成员一律当作 public
#   m8 parser 不采集 FunctionDecl::access              ⇒ 成员函数一律当作 public
#   m9 模板克隆不带 access（cloneMethod）              ⇒ `Box<int>` 的成员退回 public
#      （★ m9 的集成侧证据是 test_basics_44 —— 前三个负例都不碰模板实例，
#        只靠它们 m9 在集成侧不可观测，实测漏网过一次）
#
# 用法：./tools/verify-access-control-mutations.sh
#
# ★ 还原用 cp 备份（项目铁律：严禁 git checkout 未提交文件，B34 批次教训）。
set -u
cd "$(dirname "$0")/.."

SEMA=src/sema/semantic_analyzer.cpp
PARSER=src/parse/parser.cpp
TPL=src/sema/template_instantiation.cpp
BAK_SEMA=/tmp/acl_mut_sema.cpp
BAK_PARSER=/tmp/acl_mut_parser.cpp
BAK_TPL=/tmp/acl_mut_tpl.cpp
cp "$SEMA" "$BAK_SEMA"
cp "$PARSER" "$BAK_PARSER"
cp "$TPL" "$BAK_TPL"

restore() {
  cp "$BAK_SEMA" "$SEMA"
  cp "$BAK_PARSER" "$PARSER"
  cp "$BAK_TPL" "$TPL"
}
trap restore EXIT

# 单测：期望"有红"（至少一条失败）
run_unit() {
  local desc="$1"; local filter="$2"
  cmake --build build-linux -j6 --target unit_tests > /tmp/acl_mut_build.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获"
    grep -E "error" /tmp/acl_mut_build.log | head -3 | sed 's/^/        /'
    return 0
  fi
  local out
  out=$(./build-linux/unit_tests --gtest_filter="$filter" 2>&1)
  if echo "$out" | grep -qE "\[  FAILED  \]"; then
    echo "   ✅ $desc ⇒ 对应单测变红（已捕获）"
    echo "$out" | grep -E "^\[  FAILED  \]" | head -4 | sed 's/^/        /'
  else
    echo "   ★ 突变未被捕获（应变红却绿了）: $desc"
    echo "$out" | tail -3 | sed 's/^/        /'
  fi
}

# 集成侧：正例必须仍 rc=0、四个负例必须仍 rc=1；任一偏离即"已捕获"。
# ★ m9 只有 44 能观测到（模板实例的成员访问），其余三条不碰模板。
run_integration() {
  local desc="$1"
  ./build-linux/minicc tests/lang/test_basics_40_access_control.cpp -o /tmp/acl_pos.bin \
      > /tmp/acl_pos.log 2>&1
  local prc=$?
  ./build-linux/minicc tests/lang/test_basics_41_access_control_error.cpp -o /tmp/acl_neg1.bin \
      > /tmp/acl_neg1.log 2>&1
  local nrc1=$?
  ./build-linux/minicc tests/lang/test_basics_42_access_control_static_error.cpp -o /tmp/acl_neg2.bin \
      > /tmp/acl_neg2.log 2>&1
  local nrc2=$?
  ./build-linux/minicc tests/lang/test_basics_43_access_control_method_error.cpp -o /tmp/acl_neg3.bin \
      > /tmp/acl_neg3.log 2>&1
  local nrc3=$?
  ./build-linux/minicc tests/lang/test_basics_44_access_control_template_error.cpp -o /tmp/acl_neg4.bin \
      > /tmp/acl_neg4.log 2>&1
  local nrc4=$?
  if [ "$prc" = "0" ] && [ "$nrc1" = "1" ] && [ "$nrc2" = "1" ] && [ "$nrc3" = "1" ] && [ "$nrc4" = "1" ]; then
    echo "   ★ 突变未被集成侧捕获（rc: 正例 $prc / 负例 $nrc1,$nrc2,$nrc3,$nrc4）: $desc"
  else
    echo "   ✅ $desc ⇒ 集成侧红（rc: 正例 $prc 期望 0 / 负例 $nrc1,$nrc2,$nrc3,$nrc4 期望 1,1,1,1）"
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

SEMA = "src/sema/semantic_analyzer.cpp"
PARSER = "src/parse/parser.cpp"
TPL = "src/sema/template_instantiation.cpp"

if which == "m1":       # 判据恒放行
    patch(SEMA,
"""    if (declAccess == AccessModifier::Public) return;          // ① public ⇒ 谁都能看""",
"""    return;  // MUTATION m1: 判据恒放行""")
elif which == "m2":     # 删「同类放行」
    patch(SEMA,
"""        if (userClass == declClass) return;                    // ② 同一个类的成员""",
"""        // MUTATION m2: 删掉「同类放行」""")
elif which == "m3":     # 删「嵌套类前缀」规则
    patch(SEMA,
"""        if (userClass.size() > declClass.size() + 2 &&
            userClass.compare(0, declClass.size(), declClass) == 0 &&
            userClass.compare(declClass.size(), 2, "::") == 0) return;""",
"""        // MUTATION m3: 删掉「嵌套类前缀」规则""")
elif which == "m4":     # 删「protected + 派生」规则
    patch(SEMA,
"""        if (declAccess == AccessModifier::Protected &&
            isClassOrBaseOf(userClass, declClass)) return;""",
"""        // MUTATION m4: 删掉「protected + 派生」规则""")
elif which == "m5":     # inferVar 的限定名检查
    patch(SEMA,
"""            if (const StaticDataMember* sm =
                    findStaticDataMember(qualifier, member, &declCls)) {
                checkMemberAccess(declCls, sm->access, member, expr.location);
            }""",
"""            (void)qualifier; (void)member; (void)declCls;  // MUTATION m5""")
elif which == "m6":     # inferCall ④ 的检查
    patch(SEMA,
"""            if (!it->second->ownerClassName.empty()) {
                checkMemberAccess(it->second->ownerClassName, it->second->access,
                                  funcName, expr.location);
            }""",
"""            // MUTATION m6: 删掉函数表路径的可见性检查""")
elif which == "m7":     # parser 不采集 static 的 access
    patch(PARSER,
"""                sm.access = access;                    // [class.access]（BUGS.md B67）""",
"""                // MUTATION m7: 不采集 static 成员的 access""")
elif which == "m8":     # parser 不采集方法的 access
    patch(PARSER,
"""    func->access = access;""",
"""    // MUTATION m8: 不采集成员函数的 access""")
elif which == "m9":     # 模板克隆不带 access
    patch(TPL,
"""    newMethod->access = method->access;   // 访问级别随声明一起克隆（[class.access]）""",
"""    // MUTATION m9: 克隆体不带 access（实例成员退回 public）""")
else:
    raise SystemExit("unknown mutation " + which)
PY
}

echo "════ 突变验证：访问控制（9 条判据）════"
for m in m1 m2 m3 m4 m5 m6 m7 m8 m9; do
  restore
  mutate "$m"
  cmake --build build-linux -j6 --target minicc > /tmp/acl_mut_build2.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获: $m"
    grep -E "error" /tmp/acl_mut_build2.log | head -3 | sed 's/^/        /'
    continue
  fi
  case "$m" in
    m1) run_unit "m1 判据恒放行" 'AccessControl.*' ;;
    m2) run_unit "m2 删同类放行" 'AccessControl.*' ;;
    m3) run_unit "m3 删嵌套类前缀规则" 'AccessControl.*' ;;
    m4) run_unit "m4 删 protected+派生规则" 'AccessControl.*' ;;
    m5) run_unit "m5 删 inferVar 限定名检查" 'AccessControl.*' ;;
    m6) run_unit "m6 删函数表路径检查" 'AccessControl.*' ;;
    m7) run_unit "m7 不采集 static 的 access" 'AccessControl.*' ;;
    m8) run_unit "m8 不采集方法的 access" 'AccessControl.*' ;;
    m9) run_unit "m9 模板克隆不带 access" 'AccessControl.*' ;;
  esac
  run_integration "$m"
done
restore
cmake --build build-linux -j6 --target minicc unit_tests > /dev/null 2>&1
echo "════ 已还原源文件 ════"
