# 文件归集器 (FileGather)

[简体中文](README.md) | [English](README.en.md) | [Español](README.es.md) | [Português](README.pt.md) | [Français](README.fr.md) | [Deutsch](README.de.md) | [日本語](README.ja.md) | [한국어](README.ko.md)

[![Version](https://img.shields.io/badge/version-0.2.2-blue.svg)](https://github.com/bg2foa/FileGather/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64%20%2F%20x86-lightgrey.svg)](#)
[![Language](https://img.shields.io/badge/language-C%2B%2B17-00599C.svg)](#)
[![License](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)

**FileGather (文件归集器)** es una utilidad minimalista para recopilar y organizar archivos en Windows con un diseño plano en blanco, negro y azul. Compilada de forma estática con C++17 nativo y la API de Win32, funciona como un único ejecutable sin dependencias externas y ofrece una interfaz gráfica (GUI) de dos paneles, una interfaz de línea de comandos (CLI) para automatización y localización completa en diez idiomas (chino simplificado, chino tradicional, inglés, francés, alemán, japonés, coreano, portugués, ruso y español).

---

## Características principales

- **Compatibilidad con almacenamiento de teléfonos por USB (MTP / WPD)**: cuando se conecta un teléfono a Windows mediante USB (modo MTP de Android «Transferencia de archivos», almacenamiento portátil de iPhone o almacenamiento masivo USB), los paneles izquierdo (**Carpeta de origen**) y derecho (**Carpeta de destino**) permiten seleccionar, examinar, crear carpetas y transferir archivos hacia o desde el teléfono (`mtp://<NombreTeléfono>/<Almacén>/...`). Incluye detección automática de conexión y desconexión, además de soporte directo de rutas `mtp://` en la CLI.
- **Recopilación de archivos del mismo tipo**: reúne archivos que coincidan con categorías seleccionadas o extensiones personalizadas desde una carpeta de origen (de forma recursiva incluyendo subcarpetas, o solo la carpeta actual) mediante **Mover** o **Copiar** (la carpeta de origen y la de destino pueden ser la misma).
- **Tipos de archivo y extensiones unificados**: categorías predefinidas (Imágenes, Videos, Audio, Documentos, Archivos comprimidos, Instaladores, Código y configuración, Todos los archivos), más la casilla opcional **Otro** para introducir extensiones personalizadas (con marcador unificado `ej. .jpg, .png (separado por comas)`; admite letras, dígitos, `.`, comas inglesas `,` y espacios).
- **Gestión segura de duplicados y estructura**:
  - **Duplicados**: renombrado automático (`nombre (1).ext`), omitir existentes, sobrescribir si es más reciente o sobrescribir directamente;
  - **Estructura de destino**: todo en la carpeta de destino o agrupado en subcarpetas por extensión;
  - **Protecciones de seguridad**: omite automáticamente la subcarpeta de destino si está dentro del origen para evitar bucles infinitos; evita sobrescribir cuando origen y destino coinciden; permite limpiar subcarpetas vacías tras mover, omitir archivos con mismo nombre y tamaño, y cancelar operaciones en curso de forma segura.
- **Ventana plana fija 3:2 y localización en diez idiomas**: paleta estricta en blanco, negro y azul (rojo reservado para advertencias, errores y detener), ventana fija 3:2 no redimensionable sin botón de maximizar. Por defecto en chino simplificado, con cambio instantáneo desde el menú desplegable **Idioma** entre **Idioma del sistema**, **简体中文, [Chinese (Simplified)]**, **繁體中文, [Chinese (Traditional)]**, **English, [English]**, **Français, [French]**, **Deutsch, [German]**, **日本語, [Japanese]**, **한국어, [Korean]**, **Português, [Portuguese]**, **Русский, [Russian]** y **Español, [Spanish]** (manteniendo el idioma del sistema arriba y ordenando los idiomas como chino simplificado, chino tradicional y luego el resto por orden alfabético en inglés, con preferencia guardada por usuario). La localización cubre la ventana principal, opciones, diálogo Acerca de, selector local/teléfono, registros, CLI (`--lang`), instalador y desinstalador.
- **Doble distribución (compilación nativa estática x64 y x86)**:
  - **Instalador (`build/x64/FileGather-Setup-x64.exe` / `build/x86/FileGather-Setup-x86.exe`)**: ruta predeterminada `C:\Program Files\bg2foa-tools\FileGather`; al elegir una carpeta mediante **Examinar...** se instala automáticamente en `<directorio>\bg2foa-tools\FileGather`, mientras que editar el cuadro de texto directamente respeta exactamente la ruta escrita. Tanto el instalador como el desinstalador están localizados en diez idiomas y siguen el idioma de la interfaz de Windows por defecto sin botón de cambio. Incluye comprobación SemVer, accesos directos en menú Inicio y escritorio, menú contextual de carpetas y desinstalador estándar (limpia accesos directos localizados y elimina `bg2foa-tools` solo si queda vacía).
  - **Versión portátil de un solo archivo (`build/x64/FileGather-x64.exe` / `build/x86/FileGather-x86.exe`)**: ejecutable independiente con todas las funciones de GUI y CLI sin modificar el registro del sistema.
- **Doble modo GUI y CLI**: abre la interfaz gráfica sin argumentos y ofrece los subcomandos `gather` y `scan` (con `--lang` y `--json`) para scripts y automatización.

---

## Estructura del proyecto

```text
FileGather/
├── build.ps1                     # Script de pruebas unitarias y compilación x64/x86
├── LICENSE                       # Licencia pública general GNU v3.0
├── README.md                     # Documentación en chino simplificado (predeterminada)
├── README.en.md                  # Documentación en inglés
├── README.es.md                  # Documentación en español
├── README.pt.md                  # Documentación en portugués
├── README.fr.md                  # Documentación en francés
├── README.de.md                  # Documentación en alemán
├── README.ja.md                  # Documentación en japonés
├── README.ko.md                  # Documentación en coreano
├── .gitignore                    # Reglas de exclusión de Git
├── src/
│   ├── main.cpp                  # Punto de entrada (GUI / CLI / instalado)
│   ├── core/                     # Motor de recopilación, escaneo y almacenamiento móvil
│   ├── gui/                      # Interfaz gráfica plana Win32 (app / dialogs / icons / i18n*)
│   ├── cli/                      # Subcomandos CLI (gather / scan / --lang / --json)
│   ├── shell/                    # Menú contextual de carpetas y detección de instalación
│   ├── setup/                    # Instalador LZMS autoextraíble y desinstalador
│   ├── tools/                    # Empaquetador LZMS (pack_payload)
│   └── res/                      # Icono original, manifiestos y recursos de versión (.rc)
├── tests/
│   └── test_core.cpp             # Pruebas unitarias, rutas de instalación y 10 idiomas
└── build/                        # Binarios compilados por arquitectura
    ├── x64/                      # x64 (FileGather-x64.exe / FileGather-Setup-x64.exe)
    └── x86/                      # x86 (FileGather-x86.exe / FileGather-Setup-x86.exe)
```

---

## Compilación y pruebas

### Requisitos previos

- Windows 10 / Windows 11
- Cadena de herramientas **LLVM-MinGW (UCRT)** (`x86_64-w64-mingw32-clang++.exe` e `i686-w64-mingw32-clang++.exe`, `windres` y `llvm-readobj`; instale `MartinStorsjo.LLVM-MinGW.UCRT` mediante WinGet o defina `LLVM_MINGW_BIN`)

### Comandos de compilación

Ejecute en PowerShell dentro del directorio raíz del código fuente:

```powershell
# Ejecutar pruebas unitarias y compilar las 4 versiones en build\x64\ y build\x86\
.\build.ps1

# Recompilación rápida sin pruebas
.\build.ps1 -SkipTests
```

Los binarios generados en `build/x64/` y `build/x86/` son:
- `FileGather-Setup-x64.exe` / `FileGather-Setup-x86.exe`: instaladores autoextraíbles
- `FileGather-x64.exe` / `FileGather-x86.exe`: ejecutables portátiles de un solo archivo

---

## Uso de la línea de comandos (CLI)

```powershell
# Versión y ayuda
FileGather-x64.exe --version
FileGather-x64.exe --help --lang es-ES

# Escanear archivos coincidentes (salida JSON)
FileGather-x64.exe scan -s "D:\Fotos" -e ".jpg,.png" --json

# Mover archivos coincidentes recursivamente con renombrado automático y limpieza de carpetas vacías
FileGather-x64.exe gather -s "D:\Docs" -t "D:\Recolectados" -e ".pdf,.docx" --mode move --conflict rename --cleanup-empty

# Modo copia en subcarpetas por extensión (origen y destino pueden coincidir)
FileGather-x64.exe gather -s "D:\Medios" -t "D:\Medios" --preset image --mode copy --organize by-ext --json
```

---

## Licencia y exención de responsabilidad

Este proyecto es software libre bajo la **Licencia Pública General de GNU v3.0 (GPLv3)**. Consulte [LICENSE](LICENSE) para más detalles.

- **Permitido**: usar, copiar, modificar y redistribuir, incluso con fines comerciales.
- **Requerido**: al distribuir obras originales o derivadas, conservar el aviso de copyright y el texto de GPLv3, proporcionar el código fuente completo correspondiente y licenciar las obras derivadas bajo **GPLv3**.

**Aviso legal**: este software se proporciona «TAL CUAL», sin garantías de ningún tipo. Pruebe siempre en copias antes de mover archivos importantes de forma masiva.
