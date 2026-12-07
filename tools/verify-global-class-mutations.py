#!/usr/bin/env python3
# 定位：全局类对象两条承重规则的突变验证。
# 源码锚点：src/codegen/codegen.cpp:CodeGen::generate / CodeGen::visit(VarExpr&)。
# 动机：构建错误不算捕获；单测与集成都必须观察到行为错误。
# demo：尺寸退化 => guard 被覆盖；取址退化 => 字段访问失败。
#   GlobalClass.* 从汇编侧验证，集成 60 从运行侧验证；结束后恢复源文件并重建。
import pathlib
import resource
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'src/codegen/codegen.cpp'


def run(args, **kwargs):
    return subprocess.run(args, cwd=ROOT, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, **kwargs)


def build():
    result = run(['cmake', '--build', 'build-linux', '-j6', '--target', 'minicc', 'unit_tests'])
    if result.returncode:
        raise RuntimeError(result.stdout.decode(errors='replace'))


def no_core():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))


original = SOURCE.read_text()
mutations = [
    ('size', 'layout.totalSize));', '8u));'),
    ('address', 'leaq {}(%rip), %rax    # 类对象地址 &{}（全局）',
     'movq {}(%rip), %rax    # 类对象地址 &{}（全局）'),
]
try:
    with tempfile.TemporaryDirectory(prefix='minicc-b50-mutations-') as directory:
        binary = str(pathlib.Path(directory) / 'test')
        for name, old, new in mutations:
            count = original.count(old)
            if count != (2 if name == 'address' else 1):
                raise RuntimeError(f'{name}: unexpected anchor count {count}')
            SOURCE.write_text(original.replace(old, new))
            build()
            unit = run(['./build-linux/unit_tests', '--gtest_filter=GlobalClass.*'])
            if not unit.returncode or b'[  FAILED  ]' not in unit.stdout:
                raise RuntimeError(f'{name}: unit mutation survived')
            compilation = run(['./build-linux/minicc',
                               'tests/lang/test_basics_60_global_class.cpp', '-o', binary])
            if compilation.returncode:
                raise RuntimeError(f'{name}: compilation failure is not behavioral evidence')
            execution = run([binary], preexec_fn=no_core)
            if execution.returncode == 37:
                raise RuntimeError(f'{name}: integration mutation survived')
            print(f'{name}: unit=RED runtime={execution.returncode}', flush=True)
finally:
    SOURCE.write_text(original)
    build()
    print('restored source and rebuilt; removed task-created mutation temporary directory', flush=True)
