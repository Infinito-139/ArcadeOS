# ArcadeOS

Sistema de emulação bare-metal para Raspberry Pi 3 Model B,
desenvolvido em C++ sobre o Circle.

## Estado atual

- Inicialização bare-metal.
- Interface de menu.
- Input Manager integrado.
- Teclado USB funcional.
- Suporte a gamepads em desenvolvimento.

## Estrutura

- `arcadeos/`: código-fonte do ArcadeOS.
- `circle/`: dependência Circle, incluída como submódulo Git.

## Hardware

- Raspberry Pi 3 Model B.
- Teclado USB.

## Compilação

A compilação utiliza o ambiente de desenvolvimento e a toolchain
ARM do projeto Circle.
