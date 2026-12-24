# 文件归集器 (FileGather)

[简体中文](README.md) | [English](README.en.md) | [Español](README.es.md) | [Português](README.pt.md) | [Français](README.fr.md) | [Deutsch](README.de.md) | [日本語](README.ja.md) | [한국어](README.ko.md)

[![Version](https://img.shields.io/badge/version-0.2.2-blue.svg)](https://github.com/bg2foa/FileGather/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64%20%2F%20x86-lightgrey.svg)](#)
[![Language](https://img.shields.io/badge/language-C%2B%2B17-00599C.svg)](#)
[![License](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)

**FileGather (文件归集器)** est un utilitaire Windows minimaliste de collecte de fichiers au style plat noir, blanc et bleu. Compilé statiquement en C++17 natif avec les API Win32 sous forme d'un exécutable unique sans dépendance externe, il offre une interface graphique (GUI) à deux panneaux, une interface en ligne de commande (CLI) pour l'automatisation et une localisation complète en dix langues (chinois simplifié, chinois traditionnel, anglais, français, allemand, japonais, coréen, portugais, russe et espagnol).

---

## Fonctionnalités principales

- **Prise en charge du stockage téléphonique USB (MTP / WPD)** : lorsqu'un téléphone est connecté à Windows par USB (mode MTP « Transfert de fichiers » sous Android, stockage portable iPhone ou stockage de masse USB), les panneaux gauche (**Dossier source**) et droit (**Dossier cible**) permettent de sélectionner, parcourir, créer des dossiers et transférer des fichiers vers ou depuis le téléphone (`mtp://<NomTéléphone>/<Stockage>/...`). Détecte automatiquement les branchements/débranchements et accepte les chemins `mtp://` directement dans la CLI.
- **Collecte de fichiers du même type** : rassemble les fichiers correspondant à des catégories prédéfinies ou à des extensions personnalisées depuis un dossier source (de manière récursive avec sous-dossiers ou uniquement le dossier actuel) via **Déplacer** ou **Copier** (les dossiers source et cible peuvent être identiques).
- **Types de fichiers et extensions unifiés** : catégories prédéfinies (Images, Vidéos, Audio, Documents, Archives, Installateurs, Code et configuration, Tous les fichiers), plus l'option **Autre** permettant de saisir des extensions personnalisées (avec indication unifiée `ex. .jpg, .png (séparés par virgules)` ; accepte lettres, chiffres, `.`, virgules anglaises `,` et espaces).
- **Gestion sécurisée des doublons et de l'organisation** :
  - **Doublons** : renommage automatique (`nom (1).ext`), ignorer les existants, remplacer si plus récent ou écraser les existants ;
  - **Structure** : à plat dans le dossier cible ou classé en sous-dossiers par extension ;
  - **Protections** : ignore automatiquement le dossier cible s'il se trouve dans la source pour éviter les boucles infinies ; évite l'auto-écrasement lorsque source et cible sont identiques ; prend en charge le nettoyage des sous-dossiers vides, l'ignorance des fichiers identiques (nom et taille) et l'annulation sécurisée en cours d'opération.
- **Fenêtre plate fixe 3:2 et localisation en dix langues** : palette stricte noir, blanc et bleu (rouge réservé aux avertissements, erreurs et arrêt), fenêtre fixe 3:2 non redimensionnable sans bouton d'agrandissement. Chinois simplifié par défaut, avec changement instantané via le menu **Langue** entre **Langue du système**, **简体中文, [Chinese (Simplified)]**, **繁體中文, [Chinese (Traditional)]**, **English, [English]**, **Français, [French]**, **Deutsch, [German]**, **日本語, [Japanese]**, **한국어, [Korean]**, **Português, [Portuguese]**, **Русский, [Russian]** et **Español, [Spanish]** (langue du système en tête, puis chinois simplifié, chinois traditionnel et autres langues par ordre alphabétique anglais, préférence mémorisée par utilisateur). Couvre la fenêtre principale, les options, la boîte À propos, le sélecteur local/téléphone, les journaux, la CLI (`--lang`), l'installateur et le désinstallateur.
- **Double distribution (compilation statique native x64 et x86)** :
  - **Installateur (`build/x64/FileGather-Setup-x64.exe` / `build/x86/FileGather-Setup-x86.exe`)** : chemin par défaut `C:\Program Files\bg2foa-tools\FileGather` ; choisir un dossier via **Parcourir...** installe automatiquement dans `<dossier>\bg2foa-tools\FileGather`, tandis qu'une saisie manuelle dans le champ est respectée telle quelle. L'installateur et le désinstallateur sont entièrement localisés en dix langues et suivent par défaut la langue système de Windows sans bouton de changement. Inclut la vérification SemVer, les raccourcis menu Démarrer et Bureau, le menu contextuel des dossiers et un désinstallateur standard (nettoie les raccourcis localisés et ne supprime `bg2foa-tools` que s'il est vide).
  - **Version portable en fichier unique (`build/x64/FileGather-x64.exe` / `build/x86/FileGather-x86.exe`)** : exécutable autonome couvrant toutes les fonctions GUI et CLI sans modifier le registre Windows.
- **Double mode GUI et CLI** : lance l'interface graphique sans argument et fournit les sous-commandes `gather` et `scan` (avec `--lang` et `--json`) pour les scripts et l'automatisation.

---

## Structure du projet

```text
FileGather/
├── build.ps1                     # Script de tests unitaires et compilation x64/x86
├── LICENSE                       # Licence publique générale GNU v3.0
├── README.md                     # Documentation en chinois simplifié (par défaut)
├── README.en.md                  # Documentation en anglais
├── README.es.md                  # Documentation en espagnol
├── README.pt.md                  # Documentation en portugais
├── README.fr.md                  # Documentation en français
├── README.de.md                  # Documentation en allemand
├── README.ja.md                  # Documentation en japonais
├── README.ko.md                  # Documentation en coréen
├── .gitignore                    # Règles d'exclusion Git
├── src/
│   ├── main.cpp                  # Point d'entrée (GUI / CLI / édition installée)
│   ├── core/                     # Moteur de collecte, d'analyse et de stockage mobile
│   ├── gui/                      # Interface graphique Win32 (app / dialogs / icons / i18n*)
│   ├── cli/                      # Sous-commandes CLI (gather / scan / --lang / --json)
│   ├── shell/                    # Menu contextuel des dossiers et détection d'installation
│   ├── setup/                    # Installateur LZMS auto-extractible et désinstallateur
│   ├── tools/                    # Empaqueteur LZMS (pack_payload)
│   └── res/                      # Icône d'origine, manifestes et ressources de version (.rc)
├── tests/
│   └── test_core.cpp             # Suite de tests unitaires, chemins et 10 langues
└── build/                        # Binaires compilés par architecture
    ├── x64/                      # x64 (FileGather-x64.exe / FileGather-Setup-x64.exe)
    └── x86/                      # x86 (FileGather-x86.exe / FileGather-Setup-x86.exe)
```

---

## Compilation et tests

### Prérequis

- Windows 10 / Windows 11
- Chaîne d'outils **LLVM-MinGW (UCRT)** (`x86_64-w64-mingw32-clang++.exe` et `i686-w64-mingw32-clang++.exe`, `windres` et `llvm-readobj` ; installez `MartinStorsjo.LLVM-MinGW.UCRT` via WinGet ou définissez `LLVM_MINGW_BIN`)

### Commandes de compilation

Exécutez dans PowerShell à la racine des sources :

```powershell
# Exécuter les tests unitaires et compiler les 4 binaires dans build\x64\ et build\x86\
.\build.ps1

# Recompilation rapide sans exécuter les tests
.\build.ps1 -SkipTests
```

Les binaires générés dans `build/x64/` et `build/x86/` sont :
- `FileGather-Setup-x64.exe` / `FileGather-Setup-x86.exe` : installateurs auto-extractibles
- `FileGather-x64.exe` / `FileGather-x86.exe` : exécutables portables en fichier unique

---

## Utilisation de la ligne de commande (CLI)

```powershell
# Version et aide
FileGather-x64.exe --version
FileGather-x64.exe --help --lang fr-FR

# Analyser les fichiers correspondants (sortie JSON)
FileGather-x64.exe scan -s "D:\Photos" -e ".jpg,.png" --json

# Déplacer les fichiers récursivement avec renommage automatique et nettoyage des dossiers vides
FileGather-x64.exe gather -s "D:\Docs" -t "D:\Collecte" -e ".pdf,.docx" --mode move --conflict rename --cleanup-empty

# Mode copie classé par extension (source et cible peuvent être identiques)
FileGather-x64.exe gather -s "D:\Medias" -t "D:\Medias" --preset image --mode copy --organize by-ext --json
```

---

## Licence et avertissement

Ce projet est un logiciel libre distribué sous la **Licence publique générale GNU v3.0 (GPLv3)**. Voir [LICENSE](LICENSE) pour plus de détails.

- **Autorisé** : utilisation, copie, modification et redistribution, y compris à des fins commerciales.
- **Exigé** : la distribution d'œuvres originales ou modifiées doit conserver l'avis de copyright et le texte de la GPLv3, fournir le code source complet correspondant et placer les dérivés sous licence **GPLv3**.

**Avertissement** : ce logiciel est fourni « EN L'ÉTAT », sans garantie d'aucune sorte. Testez toujours sur des copies avant de déplacer des fichiers importants en masse.
