# PS3 Arduino Studio

Ambiente nativo de desenvolvimento Arduino para PlayStation 3.

## Plataforma-alvo
- PlayStation 3 Super Slim
- HEN 4.93
- C / PSL1GHT
- Resoluções-alvo: 1280x720 e 1920x1080

## Objetivo
Criar no próprio PS3 uma estação de desenvolvimento inspirada na organização visual do Arduino IDE 2, com editor, projetos, console e suporte a controle, teclado e mouse.

O objetivo final é operar de forma independente, sem celular, computador ou serviço externo durante o uso.

## Etapa atual: Interface 1.0
- Barra superior com Verificar, Upload e seleção de placa.
- Barra lateral para arquivos, placas, bibliotecas, depuração e busca.
- Área central do editor com numeração de linhas e realce de sintaxe.
- Console inferior expansível.
- Barra de status com posição do cursor, codificação e placa selecionada.
- Navegação por controle, teclado e mouse.

## Princípios técnicos
- Não inventar funções ou APIs do PSL1GHT.
- Confirmar cada dependência e assinatura contra o SDK utilizado.
- Não integrar compilador AVR, upload USB ou monitor serial nesta etapa.
- Testar cada etapa no console antes de avançar.

## Estrutura planejada
A estrutura de código e o sistema de build serão adicionados depois de confirmar o ambiente PSL1GHT efetivamente usado no projeto.