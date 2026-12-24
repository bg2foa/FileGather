# 文件归集器 (FileGather)

[简体中文](README.md) | [English](README.en.md) | [Español](README.es.md) | [Português](README.pt.md) | [Français](README.fr.md) | [Deutsch](README.de.md) | [日本語](README.ja.md) | [한국어](README.ko.md)

[![Version](https://img.shields.io/badge/version-0.2.2-blue.svg)](https://github.com/bg2foa/FileGather/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64%20%2F%20x86-lightgrey.svg)](#)
[![Language](https://img.shields.io/badge/language-C%2B%2B17-00599C.svg)](#)
[![License](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)

**FileGather (文件归集器)** é um utilitário minimalista para Windows destinado a reunir arquivos do mesmo tipo, construído em estilo plano preto, branco e azul. Compilado estaticamente com C++17 nativo e a API Win32 como executável único sem dependências externas, oferece uma interface gráfica (GUI) de dois painéis, interface de linha de comandos (CLI) para automação e localização completa em dez idiomas (chinês simplificado, chinês tradicional, inglês, francês, alemão, japonês, coreano, português, russo e espanhol).

---

## Principais recursos

- **Suporte a armazenamento de celular via USB (MTP / WPD)**: quando um celular é conectado ao Windows via USB (modo MTP «Transferência de arquivos» no Android, armazenamento portátil no iPhone ou armazenamento em massa USB), tanto o painel esquerdo (**Pasta de origem**) quanto o direito (**Pasta de destino**) permitem selecionar, navegar, criar pastas e transferir arquivos de ou para o celular (`mtp://<NomeTelefone>/<Armazenamento>/...`). Detecta automaticamente conexão e desconexão, além de aceitar caminhos `mtp://` diretamente na CLI.
- **Coleta de arquivos do mesmo tipo**: reúne arquivos correspondentes a categorias predefinidas ou extensões personalizadas a partir da pasta de origem (recursivamente com subpastas ou apenas a pasta atual) usando **Mover** ou **Copiar** (origem e destino podem ser a mesma pasta).
- **Tipos e extensões unificados**: categorias predefinidas (Imagens, Vídeos, Áudio, Documentos, Arquivos compactados, Instaladores, Código e configuração, Todos os arquivos), além da opção **Outro** para extensões personalizadas (com texto de exemplo `ex.: .jpg, .png (separado por vírgulas)`; permite letras, dígitos, `.`, vírgulas inglesas `,` e espaços).
- **Tratamento seguro de duplicados e organização**:
  - **Duplicados**: renomear automaticamente (`nome (1).ext`), ignorar existentes, substituir se mais recente ou sobrescrever existentes;
  - **Estrutura**: direto na pasta de destino ou organizado em subpastas por extensão;
  - **Proteções**: ignora automaticamente a subpasta de destino quando ela está dentro da origem para evitar loops infinitos; evita sobrescrita quando origem e destino são iguais; limpa subpastas vazias após mover, ignora arquivos de mesmo nome e tamanho e oferece cancelamento seguro durante a operação.
- **Janela plana fixa 3:2 e localização em dez idiomas**: visual preto, branco e azul (vermelho reservado para avisos, erros e parada), proporção fixa 3:2 sem redimensionamento e sem botão de maximizar. Padrão em chinês simplificado com alternância imediata pelo menu **Idioma** entre **Idioma do sistema**, **简体中文, [Chinese (Simplified)]**, **繁體中文, [Chinese (Traditional)]**, **English, [English]**, **Français, [French]**, **Deutsch, [German]**, **日本語, [Japanese]**, **한국어, [Korean]**, **Português, [Portuguese]**, **Русский, [Russian]** e **Español, [Spanish]** (mantendo o idioma do sistema no topo e ordenando os idiomas por chinês simplificado, chinês tradicional e demais idiomas em ordem alfabética inglesa, com preferência persistida por usuário). Abrange janela principal, opções, diálogo Sobre, seletor local/celular, logs, CLI (`--lang`), instalador e desinstalador.
- **Distribuição dupla (compilação nativa estática x64 e x86)**:
  - **Instalador (`build/x64/FileGather-Setup-x64.exe` / `build/x86/FileGather-Setup-x86.exe`)**: caminho padrão `C:\Program Files\bg2foa-tools\FileGather`; escolher uma pasta em **Procurar...** instala automaticamente em `<pasta>\bg2foa-tools\FileGather`, enquanto editar o campo diretamente instala exatamente no caminho digitado. Instalador e desinstalador totalmente localizados em dez idiomas, seguindo o idioma da interface do Windows por padrão sem botão de troca. Inclui verificação SemVer, atalhos no menu Iniciar e na área de trabalho, menu de contexto de pastas e desinstalador padrão (limpa atalhos localizados e remove `bg2foa-tools` apenas se estiver vazia).
  - **Versão portátil em arquivo único (`build/x64/FileGather-x64.exe` / `build/x86/FileGather-x86.exe`)**: executável independente com todos os recursos de GUI e CLI sem alterar o registro do Windows.
- **Modos GUI e CLI**: inicia a interface gráfica sem argumentos e fornece os subcomandos `gather` e `scan` (com `--lang` e `--json`).

---

## Estrutura do projeto

```text
FileGather/
├── build.ps1                     # Script de testes unitários e compilação x64/x86
├── LICENSE                       # Licença Pública Geral GNU v3.0
├── README.md                     # Documentação em chinês simplificado (padrão)
├── README.en.md                  # Documentação em inglês
├── README.es.md                  # Documentação em espanhol
├── README.pt.md                  # Documentação em português
├── README.fr.md                  # Documentação em francês
├── README.de.md                  # Documentação em alemão
├── README.ja.md                  # Documentação em japonês
├── README.ko.md                  # Documentação em coreano
├── .gitignore                    # Regras de exclusão do Git
├── src/
│   ├── main.cpp                  # Ponto de entrada (GUI / CLI / versão instalada)
│   ├── core/                     # Motor de coleta, verificação de pastas e armazenamento móvel
│   ├── gui/                      # Interface gráfica Win32 (app / dialogs / icons / i18n*)
│   ├── cli/                      # Subcomandos CLI (gather / scan / --lang / --json)
│   ├── shell/                    # Menu de contexto de pastas e detecção de instalação
│   ├── setup/                    # Instalador LZMS autoextraível e desinstalador
│   ├── tools/                    # Empacotador LZMS (pack_payload)
│   └── res/                      # Ícone original, manifestos e recursos de versão (.rc)
├── tests/
│   └── test_core.cpp             # Testes unitários, caminhos de instalação e 10 idiomas
└── build/                        # Binários compilados por arquitetura
    ├── x64/                      # x64 (FileGather-x64.exe / FileGather-Setup-x64.exe)
    └── x86/                      # x86 (FileGather-x86.exe / FileGather-Setup-x86.exe)
```

---

## Compilação e testes

### Pré-requisitos

- Windows 10 / Windows 11
- Toolchain **LLVM-MinGW (UCRT)** (`x86_64-w64-mingw32-clang++.exe` e `i686-w64-mingw32-clang++.exe`, `windres` e `llvm-readobj`; instale `MartinStorsjo.LLVM-MinGW.UCRT` pelo WinGet ou defina `LLVM_MINGW_BIN`)

### Comandos de compilação

Execute no PowerShell na raiz do projeto:

```powershell
# Executar testes unitários e compilar as 4 versões em build\x64\ e build\x86\
.\build.ps1

# Recompilação rápida sem testes
.\build.ps1 -SkipTests
```

Os binários gerados em `build/x64/` e `build/x86/` são:
- `FileGather-Setup-x64.exe` / `FileGather-Setup-x86.exe`: instaladores autoextraíveis
- `FileGather-x64.exe` / `FileGather-x86.exe`: executáveis portáteis em arquivo único

---

## Uso da linha de comandos (CLI)

```powershell
# Versão e ajuda
FileGather-x64.exe --version
FileGather-x64.exe --help --lang pt-BR

# Verificar arquivos correspondentes (saída JSON)
FileGather-x64.exe scan -s "D:\Fotos" -e ".jpg,.png" --json

# Mover arquivos recursivamente com renomeação automática e limpeza de pastas vazias
FileGather-x64.exe gather -s "D:\Docs" -t "D:\Coletados" -e ".pdf,.docx" --mode move --conflict rename --cleanup-empty

# Modo cópia em subpastas por extensão (origem e destino podem ser iguais)
FileGather-x64.exe gather -s "D:\Midia" -t "D:\Midia" --preset image --mode copy --organize by-ext --json
```

---

## Licença e isenção de responsabilidade

Este projeto é software livre sob a **GNU General Public License v3.0 (GPLv3)**. Consulte [LICENSE](LICENSE) para detalhes.

- **Permitido**: usar, copiar, modificar e redistribuir, inclusive para fins comerciais.
- **Obrigatório**: ao distribuir obras originais ou modificadas, manter o aviso de direitos autorais e o texto da GPLv3, fornecer o código-fonte correspondente completo e licenciar obras derivadas sob **GPLv3**.

**Aviso**: este software é fornecido "NO ESTADO EM QUE SE ENCONTRA", sem garantias de qualquer tipo. Sempre teste em cópias antes de mover arquivos importantes em lote.
