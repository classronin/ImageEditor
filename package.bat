@echo off
rem 打 0 压缩干净源码包：ImageEditor-src-<yyyymmdd>.zip
rem 只含编译/自检必需文件；第三方源码用 .gitkeep 占位
setlocal
set HERE=%~dp0
set STAMP=%DATE:~0,4%%DATE:~5,2%%DATE:~8,2%
python "%HERE%tools\pack_src.py" "ImageEditor-src-%STAMP%.zip"
if errorlevel 1 (
  echo [FAIL] 打包失败
  exit /b 1
)
echo [ OK ] 已生成 ImageEditor-src-%STAMP%.zip
