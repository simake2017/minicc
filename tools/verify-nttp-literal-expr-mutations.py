#!/usr/bin/env python3
# 定位：布尔/字符字面量作 NTTP 常量表达式的两道工序的突变验证（learn/76）。
# 源码锚点：src/parse/parser.cpp 的 parseTemplateArgumentList（KwTrue/KwFalse 前瞻）
#   与 src/ast/constant_folder.cpp 的 literalValue（折叠输入面）。
# 动机：构建错误不算捕获。每个突变都必须被【观测点】抓到，缺一不算验证。
#
# ★ 三种观测模式：
#   'run'      编译通过，运行值与修复后的期望值不同（真·行为证据）
#   'has'      修复后日志含某标记，突变后必须消失（产物类观测，如实例的推导类型）
#   'has-not'  突变后某段文案必须"出现"；没出现就是突变无效
#              —— m1 突变后合法程序被拒，运行 rc 无从谈起，
#                 可观测行为就是那条「未声明标识符」的诊断。
# ★ 四种模式的差别不是风格：m1/m4 的突变结果是「合法程序被拒」或「值不变只是形态变」，
#   运行 rc 抓不到它们；只有日志/诊断才承重。
#
# demo：
#   ① 布尔前瞻退场            => `K<true + 1>` 退回比较链，报 use of undeclared identifier 'K'
#   ② 布尔字面量的值取反      => `K<true + 1>` 得 1（应 2），运行 rc 变
#   ③ 字符字面量的值整体 +1   => `K<'A' + 1>` 得 67（应 66），运行 rc 变
# 结束后恢复源文件并重建。
import pathlib
import resource
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
PARSER = ROOT / 'src/parse/parser.cpp'
FOLDER = ROOT / 'src/ast/constant_folder.cpp'
CASE_82 = 'tests/tmpl/test_tmpl_82_nttp_char_bool_expr.cpp'   # 编译通过，rc=191
CASE_83 = 'tests/tmpl/test_tmpl_83_nttp_long_expr.cpp'         # 编译通过，rc=43

# (名字, 源文件, 原片段, 替换片段, 锚点个数, 集成用例, 模式, 期望值)
MUTATIONS = [
    ('bool-forwarding-off', PARSER,
     '                if (m_pos + 1 < m_tokens.size()\n'
     '                    && isExprContinuation(m_tokens[m_pos + 1].type)) {\n'
     '                    goto parseConstExprArg;\n'
     '                }\n'
     '                bool b = check(TokenType::KwTrue);',
     '                bool b = check(TokenType::KwTrue);   // 突变：前瞻退场',
     1, CASE_82, 'has-not', "use of undeclared identifier 'K'"),
    ('bool-value-flipped', FOLDER,
     'return IV{static_cast<BoolLiteralExpr&>(*e).value ? 1 : 0, Type::makeBool()};',
     'return IV{static_cast<BoolLiteralExpr&>(*e).value ? 0 : 1, Type::makeBool()};',
     1, CASE_82, 'run', 191),
    ('char-value-shifted', FOLDER,
     'return IV{static_cast<CharLiteralExpr&>(*e).value, Type::makeChar()};',
     'return IV{static_cast<CharLiteralExpr&>(*e).value + 1, Type::makeChar()};',
     1, CASE_82, 'run', 191),
    # ★ 折出的字面量丢掉形态：值不变（5 还是 5），运行 rc 仍是 43 ——
    #   观测点只能是日志里的推导类型（[temp.param]/6 的 auto 反推）。
    ('folded-type-dropped', FOLDER,
     'return std::make_shared<IntLiteralExpr>(\n'
     '                        *v, usualArithType(lhs->type, rhs->type));',
     'return std::make_shared<IntLiteralExpr>(*v);   // 突变：形态退场',
     1, CASE_83, 'has', "'N' := long"),
]


def run(args, **kwargs):
    return subprocess.run(args, cwd=ROOT, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, **kwargs)


def build():
    result = run(['cmake', '--build', 'build-linux', '-j6',
                  '--target', 'minicc', 'unit_tests'])
    if result.returncode:
        raise RuntimeError(result.stdout.decode(errors='replace'))


def no_core():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))


originals = {PARSER: PARSER.read_text(), FOLDER: FOLDER.read_text()}
try:
    with tempfile.TemporaryDirectory(prefix='minicc-nttp-literal-mutations-') as directory:
        binary = str(pathlib.Path(directory) / 'test')
        for name, source, old, new, expected_count, case, mode, expected in MUTATIONS:
            # 每轮先把所有源文件复位，避免「两个突变叠加」条件下的假阴性。
            for path, text in originals.items():
                path.write_text(text)
            count = originals[source].count(old)
            if count != expected_count:
                raise RuntimeError(f'{name}: unexpected anchor count {count}')
            source.write_text(originals[source].replace(old, new))
            build()
            unit = run(['./build-linux/unit_tests',
                        '--gtest_filter=ConstFoldLiterals.*'])
            if not unit.returncode or b'[  FAILED  ]' not in unit.stdout:
                raise RuntimeError(f'{name}: unit mutation survived')
            compilation = run(['./build-linux/minicc', case, '-o', binary])
            text = '\n'.join(
                line for line in compilation.stdout.decode(errors='replace').splitlines()
                if '[src-line]' not in line)
            if mode == 'has':
                # 修复后日志【含】该标记；突变后必须消失。
                if expected in text:
                    raise RuntimeError(f'{name}: marker survived ({expected})')
                print(f'{name}: unit=RED marker-gone({expected})', flush=True)
            elif mode == 'has-not':
                # 修复后日志【不含】该标记；突变后必须冒出来。
                if expected not in text:
                    raise RuntimeError(f'{name}: mutation survived (no diagnostic)')
                print(f'{name}: unit=RED diagnostic={expected}', flush=True)
            else:
                if compilation.returncode:
                    raise RuntimeError(
                        f'{name}: compilation failure is not behavioral evidence\n'
                        + '\n'.join(text.splitlines()[-6:]))
                execution = run([binary], preexec_fn=no_core)
                if execution.returncode == expected:
                    raise RuntimeError(f'{name}: integration mutation survived')
                print(f'{name}: unit=RED runtime={execution.returncode}', flush=True)
finally:
    for source, text in originals.items():
        source.write_text(text)
    build()
    print('restored source and rebuilt; removed task-created mutation temporary directory',
          flush=True)
