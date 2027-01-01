"""Compile the production session boundary with host doubles for Android/GL."""
import os
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[3]
out = root / "build/work/restart-session"
out.mkdir(parents=True, exist_ok=True)
os.environ.update(TEMP=str(out), TMP=str(out), TMPDIR=str(out))
src = root / "app/src/main/cpp/engine"
engine = (src / "pk_main.c").read_text(encoding="utf-8")
begin = engine.index("/* Android session boundary */")
end = engine.index("/* End Android session boundary */", begin)
frames = engine[engine.index("/* These used to be function statics"):engine.index("static void run_frame(void)\n{")]
(out / "session.inc").write_text(engine[begin:end] + frames, encoding="utf-8")
gl_start = engine.index("    pk_uiw_shutdown();")
target_start = engine.rindex("\n    pk_trophyui_", 0, gl_start) + 1
target_end = engine.index("\n", target_start) + 1
targets = engine[target_start:target_end] + engine[gl_start:engine.index("    pk_ui_shutdown();")]
(out / "targets.inc").write_text(targets, encoding="utf-8")
jni = (src / "android_engine_jni.c").read_text(encoding="utf-8")
parts = [jni[jni.index("static _Atomic int g_target_fps"):jni.index("JNIEXPORT jboolean JNICALL")]]
for name in ("init", "frame", "shutdown", "nativeGetTargetFps"):
    pos = jni.index("Java_com_nativeruntimetest_NativeEngine_" + name + "(")
    parts.append(jni[jni.rindex("JNIEXPORT", 0, pos):jni.index("\n}", pos) + 2])
(out / "jni.inc").write_text("\n".join(parts), encoding="utf-8")
test = Path(__file__).with_name("session.c")
if os.name == "nt":
    vc = Path(os.environ.get("ProgramFiles(x86)", "")) / (
        "Microsoft Visual Studio/2022/BuildTools/VC/Auxiliary/Build/vcvars64.bat")
    setup = f'call "{vc}" >nul && ' if vc.exists() else ""
    command = (setup + f'cl /nologo /utf-8 /std:c11 /experimental:c11atomics /W4 /WX '
               f'/I. "{test}" /Fe:session.exe')
    subprocess.run(command, cwd=out, shell=True, check=True)
    binary = out / "session.exe"
else:
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I.",
                    str(test), "-o", "session"], cwd=out, check=True)
    binary = out / "session"
for case in ("restart", "watch", "video", "save", "settings", "init", "destroy"):
    subprocess.run([binary, case], cwd=out, check=True)
