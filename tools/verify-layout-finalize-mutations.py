#!/usr/bin/env python3
# 定位：N4「对象布局与虚表组一次定稿」的承重判据的突变验证（learn/74）。
# 源码锚点：src/sema/semantic_analyzer.cpp 的 placeBaseSubobjects / layoutFields /
#   layoutVTableGroup，以及方法循环里的主表追加点。
# 动机：构建错误不算捕获；每个突变都必须被【观测点】抓到，缺一不算验证。
#
# ★ 观测点分两类，为什么不能都用运行 rc：
#   布局偏差本身是【静默】的 —— 字段偏移与基类偏移出自同一份布局，自洽，
#   程序照跑，运行值一模一样（learn/74 的核心教训）。所以「对齐」类突变只能靠
#   【布局产物】观测（Sema 打出的字段偏移行）；而「槽偏移 / 槽序 / thunk」类突变
#   会改变运行期派发与 this，运行 rc 就是硬证据。
#
# demo：
#   ① 基类摆放退回硬编码 8  => Y 从 +4 漂到 +8（标记消失 + 单测红）
#   ② 字段起点退回硬编码 8  => z 从 +8 漂到 +12（标记消失 + 单测红）
#   ③ 槽偏移整体 +8         => codegen 从地址点读错一格（单测红 + 运行值变）
#   ④ thunk 退回「段偏移取反」=> 中间基类情形 this 落到 Y 子对象（单测红 + 运行值变）
#   ⑤ 主表追加改成插到最前   => 槽序与 clang 不符（单测红 + 运行值变）
# 结束后恢复源文件并重建。
import pathlib
import resource
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SEMA = ROOT / 'src/sema/semantic_analyzer.cpp'
CODEGEN = ROOT / 'src/codegen/codegen.cpp'

# (名字, 源文件, 原片段, 替换片段, 锚点个数, 集成用例, 观测方式, 期望值)
#   观测方式 'run'    => 运行退出码必须 != 期望值（修复后的值）
#   观测方式 'marker' => 修复后日志含该标记，突变后必须【不含】
# ★ m3 的突变点放在【CodeGen 的读取侧】而不是 Sema 的写入侧：后者的自检
#   （verifyVTableGroup 的槽序一致性）会当场拒收，编译失败不算行为证据。
MUTATIONS = [
    ('align-base-hardcoded-8', SEMA,
     'sub.offset = alignTo(place, baseAlign);   // ★ 按基类自身对齐，不再硬编码 8',
     'sub.offset = alignTo(place, 8);',
     1, 'tests/mi/test_mi_17_layout_alignment.cpp', 'marker', '+4: Y.y : int'),
    ('align-field-hardcoded-8', SEMA,
     'const uint32_t fieldAlign = alignOf(field.type);      // 对齐要求（递归 max）',
     'const uint32_t fieldAlign = 8;',
     1, 'tests/mi/test_mi_17_layout_alignment.cpp', 'marker', '+8: z : int'),
    ('address-point-offset-shifted', CODEGEN,
     '        vtableOffset, vtableOffset));',
     '        vtableOffset + 8, vtableOffset));',
     1, 'tests/mi/test_mi_18_thunk_intermediate_base.cpp', 'run', 231),
    ('thunk-segment-negation', SEMA,
     'entry.thunkAdjust = entry.targetSubobjectOffset - static_cast<int>(seg.offset);',
     'entry.thunkAdjust = -static_cast<int>(seg.offset);',
     1, 'tests/mi/test_mi_18_thunk_intermediate_base.cpp', 'run', 231),
    ('primary-slot-order', SEMA,
     'primaryEntries.push_back(entry);',
     'primaryEntries.insert(primaryEntries.begin(), entry);',
     1, 'tests/mi/test_mi_14_secondary_override_primary_slot.cpp', 'run', 231),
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


originals = {SEMA: SEMA.read_text(), CODEGEN: CODEGEN.read_text()}
try:
    with tempfile.TemporaryDirectory(prefix='minicc-layout-finalize-mutations-') as directory:
        binary = str(pathlib.Path(directory) / 'test')
        for name, source, old, new, expected_count, case, mode, expected in MUTATIONS:
            original = originals[source]
            count = original.count(old)
            if count != expected_count:
                raise RuntimeError(f'{name}: unexpected anchor count {count}')
            source.write_text(original.replace(old, new))
            build()
            unit = run(['./build-linux/unit_tests',
                        '--gtest_filter=ClassLayoutFinalize.*:VTableSegments.*'])
            if not unit.returncode or b'[  FAILED  ]' not in unit.stdout:
                raise RuntimeError(f'{name}: unit mutation survived')
            compilation = run(['./build-linux/minicc', case, '-o', binary])
            if compilation.returncode:
                raise RuntimeError(f'{name}: compilation failure is not behavioral evidence')
            if mode == 'marker':
                text = compilation.stdout.decode(errors='replace')
                if expected in text:
                    raise RuntimeError(f'{name}: layout marker survived ({expected})')
                print(f'{name}: unit=RED layout-marker-gone({expected})', flush=True)
            else:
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
