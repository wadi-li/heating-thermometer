"""Убираем локальные пути из диагностических строк готовой прошивки."""

from pathlib import Path

Import("env")

for root, label in (
    (env.subst("$PROJECT_DIR"), "firmware"),
    (env.GetProjectConfig().get("platformio", "packages_dir"), "pio-packages"),
):
    path = Path(root)
    for prefix in sorted({str(path), path.as_posix()}):
        env.Append(CCFLAGS=[f"-fmacro-prefix-map={prefix}={label}"])
