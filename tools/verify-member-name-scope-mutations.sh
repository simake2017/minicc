#!/usr/bin/env bash
# 突变验证：摘掉本批的判据 ⇒ 对应单测/集成用例必须变红（红线 ⑦）
#
# 本批的判据（BUGS.md B70/B71/B72 —— 成员名字的作用域边界）：
#   m1 成员方法重新占用 m_functionMap 的【裸名键】
#      ⇒ 类外裸调用/裸用成员名不再被拒（B70/B71 复现）
#   m2 删掉「类内裸调用」入口（当前类作用域 → 类方法表）
#      ⇒ 类内裸调用 `f()` 查不到，正例 48 失败
#   m3 删掉「裸调用改写为 this->f(...)」
#      ⇒ 带参裸调用按普通函数发射，实参错位（B72 复现，rc 23 → 错值）
#
# 用法：./tools/verify-member-name-scope-mutations.sh
#
# ★ 还原用 cp 备份（项目铁律：严禁 git checkout 未提交文件，B34 批次教训）。
set -u
cd "$(dirname "$0")/.."

SEMA=src/sema/semantic_analyzer.cpp
BAK=/tmp/mns_mut_sema.cpp
cp "$SEMA" "$BAK"
trap 'cp "$BAK" "$SEMA"' EXIT

run_unit() {
  local desc="$1"
  cmake --build build-linux -j6 --target unit_tests > /tmp/mns_build.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获"
    grep -E "error:" /tmp/mns_build.log | head -3 | sed 's/^/        /'
    return 0
  fi
  local out
  out=$(./build-linux/unit_tests --gtest_filter='MemberNameScope.*' 2>&1)
  if echo "$out" | grep -qE "\[  FAILED  \]"; then
    echo "   ✅ $desc ⇒ 对应单测变红（已捕获）"
    echo "$out" | grep -E "^\[  FAILED  \]" | head -4 | sed 's/^/        /'
  else
    echo "   ★ 突变未被捕获（应变红却绿了）: $desc"
    echo "$out" | tail -3 | sed 's/^/        /'
  fi
}

# 集成侧：46/47 必须 rc=1 且诊断为 use of undeclared identifier；
#         48 必须 rc=0 且【运行】rc=23（★ 不能只看编译 rc —— m3 下编译照样成功，
#         错的是实参位置，只有跑起来才现形）。
run_integration() {
  local desc="$1"
  ./build-linux/minicc tests/lang/test_basics_46_member_name_outside_error.cpp \
      -o /tmp/mns46.bin > /tmp/mns46.log 2>&1; local n46=$?
  ./build-linux/minicc tests/lang/test_basics_47_member_name_as_value_error.cpp \
      -o /tmp/mns47.bin > /tmp/mns47.log 2>&1; local n47=$?
  ./build-linux/minicc tests/lang/test_basics_48_member_name_scope.cpp \
      -o /tmp/mns48.bin > /tmp/mns48.log 2>&1; local p48=$?
  local r48="-"
  if [ "$p48" = "0" ]; then /tmp/mns48.bin > /dev/null 2>&1; r48=$?; fi
  local clean=1
  [ "$n46" = "1" ] || clean=0
  [ "$n47" = "1" ] || clean=0
  grep -q "use of undeclared identifier" /tmp/mns46.log || clean=0
  grep -q "use of undeclared identifier" /tmp/mns47.log || clean=0
  [ "$p48" = "0" ] || clean=0
  [ "$r48" = "23" ] || clean=0
  if [ "$clean" = "1" ]; then
    echo "   ★ 突变未被集成侧捕获（46/47 rc=$n46,$n47 / 48 编译=$p48 运行=$r48）: $desc"
  else
    echo "   ✅ $desc ⇒ 集成侧红（46/47 rc=$n46,$n47 期望 1,1 / 48 编译=$p48 运行=$r48 期望 0,23）"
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

if which == "m1":       # 恢复裸名键
    patch("""    m_functionMap[fullName] = decl;
    m_functions.push_back(decl);""",
"""    m_functionMap[fullName] = decl;
    m_functionMap[decl->name] = decl;   // MUTATION m1: 成员重新占用裸名键
    m_functions.push_back(decl);""")
elif which == "m2":     # 删掉类内裸调用入口
    patch("""    } else if (calleeVar && !m_currentClassName.empty()
               && funcName.find("::") == std::string::npos) {""",
"""    } else if (false) {   // MUTATION m2: 删掉类内裸调用入口
        (void)calleeVar;""")
elif which == "m3":     # 删掉 this-> 改写
    patch("""                        } else if (method->isStatic) {
                            // 静态方法没有 this ⇒ 普通函数调用约定一致，按名字发射即可
                            calleeVar->name = method->mangledName;
                        } else {
                            expr.callee = makeThisMemberCallee(funcName, method->mangledName,
                                                               expr.location);
                        }""",
"""                        } else {   // MUTATION m3: 不改写，按普通函数发射
                            calleeVar->name = method->mangledName;
                        }""")
else:
    raise SystemExit("unknown mutation " + which)
PY
}

echo "════ 突变验证：成员名字的作用域边界（3 条判据）════"
for m in m1 m2 m3; do
  cp "$BAK" "$SEMA"
  mutate "$m"
  cmake --build build-linux -j6 --target minicc > /tmp/mns_build2.log 2>&1
  if [ $? -ne 0 ]; then
    echo "   ⚠️  构建失败（突变引入了编译错误）—— 视为已捕获: $m"
    grep -E "error:" /tmp/mns_build2.log | head -3 | sed 's/^/        /'
    continue
  fi
  case "$m" in
    m1) run_unit "m1 成员重新占用裸名键" ;;
    m2) run_unit "m2 删掉类内裸调用入口" ;;
    m3) run_unit "m3 删掉 this-> 改写" ;;
  esac
  run_integration "$m"
done
cp "$BAK" "$SEMA"
cmake --build build-linux -j6 --target minicc unit_tests > /dev/null 2>&1
echo "════ 已还原源文件 ════"
