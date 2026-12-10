#!/usr/bin/env python3
# 定位：模板实参「名字开头」的类型/表达式分界的突变验证（learn/75）。
# 源码锚点：src/parse/parser.cpp 的 parseTemplateArgumentList（后缀判据）、
#   src/parse/parser.h 的 TokenCheckpoint（回滚时丢弃试探日志）、
#   src/sema/semantic_analyzer.cpp 的常量表达式求值失败点。
# 动机：构建错误不算捕获。每个突变都必须被【观测点】抓到，缺一不算验证。
#
# ★ 三种观测模式，为什么不能都用运行 rc：
#   'run'      编译通过，运行值与修复后的期望值不同（真·行为证据）
#   'has'      编译输出【必须含】某段文案；突变后文案消失 ⇒ 诊断退化被抓住
#   'has-not'  编译输出【必须不含】某段文案；突变后冒出来 ⇒ 日志残影被抓住
#   —— m1 / m3 的突变结果是「合法程序被拒」或「日志多两行」，前者的运行 rc
#      无从谈起、后者程序照跑；它们的可观测行为分别是【诊断文案】与【日志内容】。
#
# demo：
#   ① 后缀判据退场（isTypeArg 恒真）=> `Box<a + 1>` 回到"吃掉 a 就 expect('>')"，
#      诊断回落成 use of undeclared identifier 'Box'
#   ② 常量求值失败不报错（退化成 0）=> `Box<foo()>` 静默变成 Box_0 并跑起来
#   ③ 回滚保留试探日志 => `Box<a + 1>` 的流水里冒出 base = a (class/tparam) 幽灵行
# 结束后恢复源文件并重建。
import pathlib
import resource
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
PARSER_CPP = ROOT / 'src/parse/parser.cpp'
PARSER_H = ROOT / 'src/parse/parser.h'
SEMA = ROOT / 'src/sema/semantic_analyzer.cpp'

OK_CASE = 'tests/tmpl/test_tmpl_80_nttp_expr_name_forms.cpp'          # 合法程序，rc=70
ERR_CASE = 'tests/tmpl/test_tmpl_81_nttp_call_arg_unsupported.cpp'    # 预期 rc=1

# (名字, 源文件, 原片段, 替换片段, 锚点个数, 集成用例, 模式, 期望值)
MUTATIONS = [
    ('suffix-check-off', PARSER_CPP,
     'isTypeArg = check(TokenType::Comma)\n'
     '                                     || check(TokenType::Greater);',
     'isTypeArg = true;   // 突变：只要 parseType 成功就当类型',
     1, ERR_CASE, 'has', 'non-type template argument is not a constant expression'),
    ('const-eval-failure-ignored', SEMA,
     '        if (!folded.has_value()) {\n'
     '            error(std::format(\n'
     '                "non-type template argument is not a constant "\n'
     '                "expression"), loc);\n'
     '        }',
     '        if (!folded.has_value()) {   // 突变：求不出值就当 0\n'
     '            folded = ConstantFolder::IntegralValue{0, Type::makeInt()};\n'
     '        }',
     1, ERR_CASE, 'run', 1),
    ('rollback-keeps-logs', PARSER_H,
     '            if (committed) {\n'
     '                // 确认：日志落盘；嵌套试探（外层还在缓冲）⇒ 并入外层缓冲，',
     '            if (true) {   // 突变：未确认也冲刷试探日志\n'
     '                // 确认：日志落盘；嵌套试探（外层还在缓冲）⇒ 并入外层缓冲，',
     1, OK_CASE, 'has-not', '[parse:type] base = a (class/tparam)'),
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


originals = {PARSER_CPP: PARSER_CPP.read_text(),
             PARSER_H: PARSER_H.read_text(),
             SEMA: SEMA.read_text()}
try:
    with tempfile.TemporaryDirectory(prefix='minicc-targ-expr-mutations-') as directory:
        binary = str(pathlib.Path(directory) / 'test')
        for name, source, old, new, expected_count, case, mode, expected in MUTATIONS:
            # ★ 每轮先把所有源文件复位：上一轮的突变若不撤销，下一轮就是在
            #   「两个突变叠加」的条件下观测，结论不成立（m2 曾因此假阴性）。
            for path, text in originals.items():
                path.write_text(text)
            original = originals[source]
            count = original.count(old)
            if count != expected_count:
                raise RuntimeError(f'{name}: unexpected anchor count {count}')
            source.write_text(original.replace(old, new))
            build()
            unit = run(['./build-linux/unit_tests',
                        '--gtest_filter=TemplateArgExpression.*'])
            if not unit.returncode or b'[  FAILED  ]' not in unit.stdout:
                raise RuntimeError(f'{name}: unit mutation survived')
            compilation = run(['./build-linux/minicc', case, '-o', binary])
            # ★ 剔掉预处理器的 [src-line] 回显：测试文件的头注释里逐字写着期望
            #   文案，回显会让 'has' 模式永远命中、突变等于没验。
            text = '\n'.join(
                line for line in compilation.stdout.decode(errors='replace').splitlines()
                if '[src-line]' not in line)
            if mode == 'has':
                if expected in text:
                    raise RuntimeError(f'{name}: diagnostic survived ({expected})')
                print(f'{name}: unit=RED diagnostic-gone({expected})', flush=True)
            elif mode == 'has-not':
                if expected not in text:
                    raise RuntimeError(f'{name}: log remnant survived ({expected})')
                print(f'{name}: unit=RED log-remnant-present({expected})', flush=True)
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
