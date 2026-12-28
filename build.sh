#!/bin/bash
set -e

echo "=== П.Е.Р.С.И.К. ПРАЙМ — C++ (Qt 6) Сборка ==="
echo ""

# Check Qt6
if ! command -v qmake6 &> /dev/null && ! command -v qmake &> /dev/null; then
    echo "[ОШИБКА] Qt 6 не найден."
    echo "Установите:"
    echo "  Ubuntu/Debian: sudo apt install qt6-base-dev qt6-networkauth-dev"
    echo "  Fedora:        sudo dnf install qt6-qtbase-devel qt6-qttools-devel"
    echo "  Arch:          sudo pacman -S qt6-base qt6-tools"
    echo "  Flatpak:       flatpak install org.freedesktop.Platform Qt"
    exit 1
fi

if ! command -v cmake &> /dev/null; then
    echo "[ОШИБКА] CMake не найден."
    echo "Установите: sudo apt install cmake"
    exit 1
fi

echo "[OK] CMake: $(cmake --version | head -1)"
echo "[OK] Qt 6:  $(qmake6 --version 2>/dev/null || qmake --version 2>/dev/null | head -1)"
echo ""

# Clean build directory
rm -rf build
mkdir -p build
cd build

# Configure
echo "=== Конфигурация ==="
cmake .. -DCMAKE_BUILD_TYPE=Release
echo ""

# Build
echo "=== Сборка ==="
make -j$(nproc)
echo ""

# Run
echo "=== Готово ==="
echo "Запуск: ./persic_prime gui"
echo "Вопрос: ./persic_prime ask \"вопрос\""
echo "Досье:  ./persic_prime persona"
echo "Проверка: ./persic_prime doctor"
