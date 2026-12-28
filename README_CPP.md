# П.Е.Р.С.И.К. «ПРАЙМ» — C++ версия (Qt 6)

Автономный терминал Носителя с графическим интерфейсом.

## Зависимости

- **CMake** 3.16+
- **Qt 6** (Widgets, Network, Concurrent, Sql)
- **libsecret-1** (для хранения API-ключей)
- **pkg-config**

### Установка на Ubuntu/Debian

```bash
sudo apt install cmake qt6-base-dev qt6-tools-dev libsecret-1-dev pkg-config
```

### Установка на Fedora

```bash
sudo dnf install cmake qt6-qtbase-devel qt6-qttools-devel libsecret-devel pkg-config
```

### Установка на Arch Linux

```bash
sudo pacman -S cmake qt6-base qt6-tools libsecret
```

## Сборка

```bash
chmod +x build.sh
./build.sh
```

Или вручную:

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

## Использование

```bash
# Графическое окно
./persic_prime gui

# С VNC-экраном
./persic_prime gui --vnc 5900

# Подключение к вашему Chrome
./persic_prime gui --attach 127.0.0.1:9222

# Через Gemini API
./persic_prime gui --gemini-key YOUR_KEY

# Один вопрос (консоль)
./persic_prime ask "вопрос"

# Текущее досье
./persic_prime persona

# Проверка окружения
./persic_prime doctor

# Управление аккаунтами
./persic_prime accounts add <имя> <ключ> [модель]
./persic_prime accounts list
./persic_prime accounts remove <имя>
```

## Аргументы CLI

| Аргумент | Описание |
|----------|----------|
| `--attach ADDRESS` | Подключиться к Chrome (127.0.0.1:9222) |
| `--webdriver-url URL` | Адрес chromedriver |
| `--chromedriver PATH` | Путь к chromedriver |
| `--chrome PATH` | Путь к Chrome/Chromium |
| `--profile PATH` | Каталог профиля браузера |
| `--visible` | Показать окно браузера |
| `--allow-shell` | Разрешить bash-команды |
| `--allow-self-edit` | Разрешить редактирование досье |
| `--name NAME` | Имя Носителя |
| `--account NAME` | Имя аккаунта Gemini |
| `--gemini-key KEY` | Gemini API ключ |
| `--gemini-model MODEL` | Модель Gemini |
| `--vnc PORT` | Порт VNC (0 = выкл) |

## Структура проекта

```
src/
├── main.cpp              # Точка входа
├── cli.cpp/.h            # CLI парсер
├── core/
│   ├── error.h/.cpp      # Система ошибок
│   ├── config.h          # Конфигурация
│   └── utils.h/.cpp      # Утилиты
├── ai/
│   ├── soul.h/.cpp       # Persona (досье)
│   ├── memory.h/.cpp     # Память/заметки
│   ├── accounts.h/.cpp   # Управление аккаунтами
│   ├── gemini.h/.cpp     # Gemini API клиент
│   ├── brain.h/.cpp      # Browser automation (WebDriver)
│   ├── tools.h/.cpp      # Инструменты (bash, файлы)
│   ├── agent.h/.cpp      # AI агент
│   ├── engine.h/.cpp     # Engine (Browser/Gemini)
│   └── registry.h/.cpp   # Реестр инструментов
└── gui/
    ├── mainwindow.h/.cpp # Главное окно
    ├── chatwidget.h/.cpp # Чат-интерфейс
    ├── dossierwidget.h/.cpp # Редактор досье
    ├── memorywidget.h/.cpp  # Редактор памяти
    ├── settingswidget.h/.cpp # Настройки
    └── converterwidget.h/.cpp # Конвертер ПМ-модулей
```

## Тема оформления

Тёмно-синяя тема с бирюзовыми голографическими акцентами:
- Фон: `rgb(5, 10, 25)`
- Панели: `rgb(8, 18, 40)`
- Бирюзовый акцент: `rgb(0, 230, 255)`
- Ответы Раи: `rgb(0, 255, 220)`
- Сообщения пользователя: `rgb(255, 190, 40)`

## Лицензия

Проект принадлежит Носителю.
