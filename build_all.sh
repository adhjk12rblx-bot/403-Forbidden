#!/bin/bash

echo "========================================="
echo "跨平台编译开始"
echo "========================================="

# 编译 Mac 版本（输出在根目录）
echo "📦 编译 macOS 版本..."
clang \
main.c \
-o Sisyphus_Mac \
-lraylib \
-framework OpenGL \
-framework Cocoa \
-framework IOKit

if [ $? -eq 0 ]; then
    echo "✅ macOS 版本编译成功！输出：Sisyphus_Mac"
else
    echo "❌ macOS 版本编译失败"
fi

echo ""

# 编译 Windows 版本（MinGW 交叉编译）
echo "📦 编译 Windows 版本..."
x86_64-w64-mingw32-gcc main.c -o Sisyphus_Win.exe -L. -lraylib -lopengl32 -lgdi32 -lwinmm


if [ $? -eq 0 ]; then
    echo "✅ Windows 版本编译成功！输出：Sisyphus_Win.exe"
else
    echo "❌ Windows 版本编译失败"
fi

echo ""
echo "========================================="
echo "编译完成！"
echo "========================================="