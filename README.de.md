# 文件归集器 (FileGather)

[简体中文](README.md) | [English](README.en.md) | [Español](README.es.md) | [Português](README.pt.md) | [Français](README.fr.md) | [Deutsch](README.de.md) | [日本語](README.ja.md) | [한국어](README.ko.md)

[![Version](https://img.shields.io/badge/version-0.2.2-blue.svg)](https://github.com/bg2foa/FileGather/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64%20%2F%20x86-lightgrey.svg)](#)
[![Language](https://img.shields.io/badge/language-C%2B%2B17-00599C.svg)](#)
[![License](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)

**FileGather (文件归集器)** ist ein minimalistisches Windows-Dienstprogramm zum Sammeln gleichartiger Dateien im flachen Schwarz-Weiß-Blau-Design. Statisch kompiliert mit nativem C++17 und der Win32-API als Einzeldatei ohne externe Laufzeitabhängigkeiten, bietet es eine zweigeteilte grafische Oberfläche (GUI), eine Kommandozeile (CLI) für Automatisierungen und vollständige Lokalisierung in zehn Sprachen (vereinfachtes Chinesisch, traditionelles Chinesisch, Englisch, Französisch, Deutsch, Japanisch, Koreanisch, Portugiesisch, Russisch und Spanisch).

---

## Hauptfunktionen

- **USB-Telefonspeicher-Unterstützung (MTP / WPD)**: Wenn ein Telefon per USB mit Windows verbunden ist (Android-MTP-Modus „Dateiübertragung“, iPhone-Wechseldatenträger oder USB-Massenspeicher), können sowohl links (**Quellordner**) als auch rechts (**Zielordner**) Ordner auf dem Telefon ausgewählt, durchsucht, erstellt und beschrieben werden (`mtp://<Telefonname>/<Speicher>/...`). Erkennt An- und Abstecken automatisch und unterstützt direkte `mtp://`-Pfade in der CLI.
- **Sammeln gleichartiger Dateien**: Sammelt Dateien nach gewählten Kategorien oder benutzerdefinierten Erweiterungen aus einem Quellordner (rekursiv inkl. Unterordnern oder nur aktueller Ordner) per **Verschieben** oder **Kopieren** (Quelle und Ziel dürfen identisch sein).
- **Einheitliche Dateitypen und Erweiterungen**: Vordefinierte Kategorien (Bilder, Videos, Audio, Dokumente, Archive, Installer, Code und Konfiguration, Alle Dateien) sowie die Option **Sonstige** für eigene Erweiterungen (mit einheitlichem Platzhalter `z. B. .jpg, .png (kommagetrennt)`; erlaubt Buchstaben, Ziffern, `.`, englische Kommas `,` und Leerzeichen).
- **Sichere Duplikatbehandlung und Ablage**:
  - **Duplikate**: automatisches Umbenennen (`Name (1).ext`), Vorhandene überspringen, Überschreiben wenn neuer oder direkt Überschreiben;
  - **Struktur**: flach im Zielordner oder nach Dateiendung in Unterordnern;
  - **Sicherheitsgrenzen**: überspringt den Zielordner automatisch, wenn er innerhalb der Quelle liegt (Endlosschleifenschutz); schützt bei identischer Quelle und Ziel vor Selbstüberschreibung; bereinigt optional leere Unterordner nach dem Verschieben, überspringt Dateien mit gleichem Namen und gleicher Größe und unterstützt sicheres Abbrechen.
- **Flaches 3:2-Festfenster und Zehn-Sprachen-Lokalisierung**: Strenges Schwarz-Weiß-Blau-Farbschema (Rot nur für Warnungen, Fehler und Stopp), nicht in der Größe veränderbares 3:2-Fenster ohne Maximieren-Schaltfläche. Standardmäßig vereinfachtes Chinesisch, mit live umschaltbarem Menü **Sprache** zwischen **Systemsprache**, **简体中文, [Chinese (Simplified)]**, **繁體中文, [Chinese (Traditional)]**, **English, [English]**, **Français, [French]**, **Deutsch, [German]**, **日本語, [Japanese]**, **한국어, [Korean]**, **Português, [Portuguese]**, **Русский, [Russian]** und **Español, [Spanish]** (Systemsprache oben, danach vereinfachtes und traditionelles Chinesisch, übrige Sprachen alphabetisch nach englischem Namen, pro Nutzer gespeichert). Vollständig lokalisiert für Hauptfenster, Optionen, Info-Dialog, Telefon-/Lokal-Auswahl, Protokolle, CLI (`--lang`), Installer und Deinstallationsprogramm.
- **Doppelte Distribution (native x64- und x86-Static-Builds)**:
  - **Installer (`build/x64/FileGather-Setup-x64.exe` / `build/x86/FileGather-Setup-x86.exe`)**: Standardpfad `C:\Program Files\bg2foa-tools\FileGather`; über **Durchsuchen...** gewählte Ordner werden automatisch in `<Ordner>\bg2foa-tools\FileGather` installiert, während direkte Eingaben im Textfeld unverändert übernommen werden. Installer und Deinstallationsprogramm sind vollständig in zehn Sprachen lokalisiert, folgen standardmäßig der Windows-Systemsprache ohne Umschalt-Schaltfläche und bieten SemVer-Prüfung, Startmenü-/Desktop-Verknüpfungen, Ordner-Kontextmenü sowie eine saubere Deinstallation (entfernt `bg2foa-tools` nur, wenn der Ordner leer ist).
  - **Portable Einzeldatei (`build/x64/FileGather-x64.exe` / `build/x86/FileGather-x86.exe`)**: Eigenständiges Einzelprogramm mit vollem GUI- und CLI-Funktionsumfang ohne Registry-Einträge.
- **GUI- und CLI-Modus**: Startet ohne Parameter in der GUI und stellt die Unterbefehle `gather` und `scan` (inkl. `--lang` und `--json`) bereit.

---

## Projektstruktur

```text
FileGather/
├── build.ps1                     # Ein-Klick-Test- und Build-Skript (x64/x86)
├── LICENSE                       # GNU General Public License v3.0
├── README.md                     # Dokumentation auf vereinfachtem Chinesisch (Standard)
├── README.en.md                  # Dokumentation auf Englisch
├── README.es.md                  # Dokumentation auf Spanisch
├── README.pt.md                  # Dokumentation auf Portugiesisch
├── README.fr.md                  # Dokumentation auf Französisch
├── README.de.md                  # Dokumentation auf Deutsch
├── README.ja.md                  # Dokumentation auf Japanisch
├── README.ko.md                  # Dokumentation auf Koreanisch
├── .gitignore                    # Git-Ausschlussregeln
├── src/
│   ├── main.cpp                  # Einstiegspunkt (GUI / CLI / Installation)
│   ├── core/                     # Sammel-, Scan- und Telefonspeicher-Engine
│   ├── gui/                      # Flache Win32-GUI (app / dialogs / icons / i18n*)
│   ├── cli/                      # CLI-Unterbefehle (gather / scan / --lang / --json)
│   ├── shell/                    # Ordner-Kontextmenü und Installationserkennung
│   ├── setup/                    # Selbstextrahierender LZMS-Installer & Deinstallation
│   ├── tools/                    # LZMS-Paketbauer (pack_payload)
│   └── res/                      # Flaches Symbol, Manifeste und Versionsressourcen (.rc)
├── tests/
│   └── test_core.cpp             # Unit-, Installationspfad- und 10-Sprachen-Tests
└── build/                        # Kompilierte Ausgaben nach Architektur
    ├── x64/                      # x64 (FileGather-x64.exe / FileGather-Setup-x64.exe)
    └── x86/                      # x86 (FileGather-x86.exe / FileGather-Setup-x86.exe)
```

---

## Kompilierung und Tests

### Voraussetzungen

- Windows 10 / Windows 11
- **LLVM-MinGW (UCRT)**-Toolchain (`x86_64-w64-mingw32-clang++.exe` und `i686-w64-mingw32-clang++.exe`, `windres` und `llvm-readobj`; `MartinStorsjo.LLVM-MinGW.UCRT` per WinGet installieren oder `LLVM_MINGW_BIN` setzen)

### Build-Befehle

Im Quellverzeichnis in PowerShell ausführen:

```powershell
# Unit- und E2E-Tests ausführen und alle 4 Programme nach build\x64\ und build\x86\ bauen
.\build.ps1

# Schnellneu-Build ohne Tests
.\build.ps1 -SkipTests
```

Erzeugte Programme unter `build/x64/` und `build/x86/`:
- `FileGather-Setup-x64.exe` / `FileGather-Setup-x86.exe`: Selbstextrahierende Installer
- `FileGather-x64.exe` / `FileGather-x86.exe`: Portable Einzeldateien

---

## Kommandozeilen-Nutzung (CLI)

```powershell
# Version und Hilfe anzeigen
FileGather-x64.exe --version
FileGather-x64.exe --help --lang de-DE

# Passende Dateien scannen (JSON-Ausgabe)
FileGather-x64.exe scan -s "D:\Fotos" -e ".jpg,.png" --json

# Passende Dateien rekursiv verschieben (mit automatischer Umbenennung und Bereinigung)
FileGather-x64.exe gather -s "D:\Docs" -t "D:\Gesammelt" -e ".pdf,.docx" --mode move --conflict rename --cleanup-empty

# Kopiermodus nach Dateiendung in Unterordner (Quelle und Ziel dürfen gleich sein)
FileGather-x64.exe gather -s "D:\Medien" -t "D:\Medien" --preset image --mode copy --organize by-ext --json
```

---

## Lizenz und Haftungsausschluss

Dieses Projekt ist freie Software unter der **GNU General Public License v3.0 (GPLv3)**. Details siehe [LICENSE](LICENSE).

- **Erlaubt**: Freie Nutzung, Vervielfältigung, Änderung und Weitergabe, auch kommerziell.
- **Erforderlich**: Bei Weitergabe unveränderter oder geänderter Fassungen müssen Urheberrechtshinweis und GPLv3-Lizenztext erhalten bleiben, der vollständige Quellcode bereitgestellt und abgeleitete Werke ebenfalls unter **GPLv3** lizenziert werden.

**Haftungsausschluss**: Diese Software wird „WIE BESEHEN“ ohne jegliche Gewährleistung bereitgestellt. Testen Sie vor dem massenhaften Verschieben wichtiger Daten stets an Kopien.
