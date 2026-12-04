"""打 0 压缩干净源码包：只收编译与自检需要的东西。

- 只带 src / cmake / tools 里的必需品和根目录的构建文件
- 第三方源码（eigen、laf）不进包，只留 .gitkeep 占位，URL 写在 CMakeLists.txt 注释里
- 文档、截图、进度日志、build 目录一律不收
"""
import hashlib
import os
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NAME = sys.argv[1] if len(sys.argv) > 1 else "ImageEditor-src.zip"
OUT = NAME if os.path.isabs(NAME) else os.path.join(ROOT, NAME)
PREFIX = "ImageEditor/"

EXCLUDE = {"src/progress.tsv"}
INCLUDE_DIRS = ["src", "cmake"]
EMPTY_DIRS = ["third_party/eigen", "third_party/laf"]
INCLUDE_FILES = [
    "CMakeLists.txt",
    "build.bat",
    "package.bat",
    "app.rc",
    "ImageEditor.ico",
    "tools/pack_src.py",
    "tools/abconv.cpp",
    "tools/make_icc_fixture.py",
    "tools/fixtures/icc_test_cmyk.jpg",
]

entries = []
for d in INCLUDE_DIRS:
    base = os.path.join(ROOT, d)
    if not os.path.isdir(base):
        raise SystemExit("missing dir: " + d)
    for dirpath, dirnames, filenames in os.walk(base):
        dirnames.sort()
        for name in sorted(filenames):
            full = os.path.join(dirpath, name)
            rel = os.path.relpath(full, ROOT).replace("\\", "/")
            if rel in EXCLUDE:
                continue
            entries.append(rel)
for rel in INCLUDE_FILES:
    full = os.path.join(ROOT, rel)
    if not os.path.isfile(full):
        raise SystemExit("missing: " + rel)
    if rel not in entries:
        entries.append(rel)

entries.sort(key=str.lower)

for d in EMPTY_DIRS:
    if not os.path.isfile(os.path.join(ROOT, d, ".gitkeep")):
        raise SystemExit("missing placeholder: " + d + "/.gitkeep")

if os.path.exists(OUT):
    os.remove(OUT)
with zipfile.ZipFile(OUT, "w", compression=zipfile.ZIP_STORED, allowZip64=True) as z:
    for rel in entries:
        z.write(os.path.join(ROOT, rel), PREFIX + rel)
    for d in EMPTY_DIRS:
        z.write(os.path.join(ROOT, d, ".gitkeep"), PREFIX + d + "/.gitkeep")

raw = open(OUT, "rb").read()
print("zip   :", OUT)
print("size  :", len(raw))
print("sha256:", hashlib.sha256(raw).hexdigest().upper())
print("files :", len(entries) + len(EMPTY_DIRS))
with zipfile.ZipFile(OUT) as z:
    bad = [i.filename for i in z.infolist() if i.compress_type != zipfile.ZIP_STORED]
    print("非 store 压缩的条目:", len(bad))
