#!/usr/bin/env python3
# 定位：vtable 段模型的三个承重判据的突变验证（BUGS.md B80/B81/B82）。
# 源码锚点：src/sema/semantic_analyzer.cpp 的主表占槽判定、段继承、对象尺寸。
# 动机：构建错误不算捕获；单测与集成都必须观察到行为错误，缺一不算验证。
# demo：主表不占槽 => 经 D* 退回 D::g；段不继承 => B* 读野 vptr；
#   尺寸拍成 8 => 相邻 guard 被冲掉。结束后恢复源文件并重建。
import pathlib
import resource
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'src/sema/semantic_analyzer.cpp'

# (名字, 原片段, 替换片段, 锚点个数, 集成用例, 修复后的退出码)
MUTATIONS = [
    ('primary-slot',
     'if (!overriddenInPrimary) {',
     'if (!overriddenInPrimary && !overriddenInSecondary) {',
     1, 'tests/mi/test_mi_14_secondary_override_primary_slot.cpp', 231),
    ('segment-inherit',
     'classType->classLayout.vtableSegments.push_back(inherited);',
     '// 突变：整段继承退场',
     2, 'tests/mi/test_mi_15_inherited_secondary_segment.cpp', 200),
    ('object-size',
     'classType->classLayout.totalSize = alignTo(offset, maxAlign);',
     'classType->classLayout.totalSize = alignTo(offset, maxAlign);\n'
     '    if (decl->fields.empty() && hasVTable) classType->classLayout.totalSize = 8;',
     1, 'tests/mi/test_mi_16_empty_derived_size.cpp', 2),
]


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
try:
    with tempfile.TemporaryDirectory(prefix='minicc-vtable-segments-mutations-') as directory:
        binary = str(pathlib.Path(directory) / 'test')
        for name, old, new, expected_count, case, fixed_rc in MUTATIONS:
            count = original.count(old)
            if count != expected_count:
                raise RuntimeError(f'{name}: unexpected anchor count {count}')
            SOURCE.write_text(original.replace(old, new))
            build()
            unit = run(['./build-linux/unit_tests', '--gtest_filter=VTableSegments.*'])
            if not unit.returncode or b'[  FAILED  ]' not in unit.stdout:
                raise RuntimeError(f'{name}: unit mutation survived')
            compilation = run(['./build-linux/minicc', case, '-o', binary])
            if compilation.returncode:
                raise RuntimeError(f'{name}: compilation failure is not behavioral evidence')
            execution = run([binary], preexec_fn=no_core)
            if execution.returncode == fixed_rc:
                raise RuntimeError(f'{name}: integration mutation survived')
            print(f'{name}: unit=RED runtime={execution.returncode}', flush=True)
finally:
    SOURCE.write_text(original)
    build()
    print('restored source and rebuilt; removed task-created mutation temporary directory',
          flush=True)
