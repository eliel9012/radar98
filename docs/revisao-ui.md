# Revisão da interface (1.2 → 2.0)

Feita no Windows 95 em português (QEMU, placa Cirrus, 64 MB), em 800×600 com 16 bits e em 640×480 com 256 cores.

| Problema na 1.2 | O que mudou na 2.0 |
|---|---|
| A janela tinha no mínimo 720×600. Em 800×600, a barra de estado, a foto, a legenda e o botão `−` ficavam atrás da barra de tarefas; em 640×480 também sumiam colunas da lista. | Mínimo de 600×400. A janela abre dentro da área livre, e maximizar não cobre a barra de tarefas. |
| As cores usavam `RGB()` sem paleta: em 256 cores, tudo virava pontilhado e o texto ficava difícil de ler. | Paleta própria com as cores da interface, a escala de altitude e as cores da foto. |
| Título das colunas, zoom e aviso só funcionavam com o mouse, e `Tab` não passava de um painel a outro. | Tudo tem tecla: `Tab`, menus com `Alt`, `A` para abrir o aviso, menu Classificar. |
| Nenhuma dica sobre os botões. | Dicas nos botões, nas colunas e nos aviões do mapa. |
| Rótulos em corpo 7, com pouco contraste sobre verde-escuro. | Rótulos escuros sobre papel claro, com o texto principal em corpo 8. |
| A lista era refeita a cada 5 s: piscava e perdia a posição. | Lista desenhada em memória, que guarda a posição e a seleção. |
| Não havia busca nem filtro. | Localizador com busca e filtro. |
| Sem gateway, o aviso só saía na barra de estado, escondida em 800×600. | Aviso sobre o mapa; os últimos dados continuam na tela. |

Antes, em 800×600 e em 640×480 com 256 cores:

![Versão 1.2 em 800×600](antes-800x600.png)

![Versão 1.2 em 640×480, 256 cores](antes-640x480-256.png)

Depois:

![Versão 2.0 em 800×600](radar98-main.png)

![Versão 2.0 em 640×480, 256 cores](radar98-640x480-256.png)
