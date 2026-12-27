# Afficher un message avec `@asm` dans Phoenix

Dans la VM Phoenix, le bloc `@asm` manipule les registres virtuels `R0` à `R15`.
Le compilateur reconnaît les instructions `MOV`, `ADD`, `SUB`, `MUL` et `DIV` en majuscules.

## Exemple exécutable

`MOV` place 40 dans `R0`, puis `ADD` ajoute 2. Le programme lit le résultat
avec `SILICON.GET(0)` et écrit sur la sortie standard si le calcul donne 42.

```phx
pub fn main() -> u32 {
    @asm {
        MOV R0, 40;
        ADD R0, 2;
    }
    if (SILICON.GET(0) == 42) {
        phx_cli_print("Bonjour Phoenix !");
    }
    return 0;
}
```

Enregistrez le bloc dans `demo.phx`, puis lancez `phxc demo.phx -o demo.bin`.
Le programme affiche `Bonjour Phoenix !`.

## Équivalent natif de l’écriture sous Linux x86-64

La VM ignore les instructions x86-64 de l’exemple initial. Voici une routine
NASM séparée qui appelle directement `write`. Elle reçoit le descripteur dans
`rdi` (1 pour la sortie standard), l’adresse du tampon dans `rsi` et sa longueur
en octets dans `rdx`, selon la convention System V AMD64.

```asm
section .text
global raw_write
raw_write:
    mov eax, 1      ; numéro de l’appel système write
    syscall
    ret             ; rax contient le nombre d’octets écrits ou une erreur négative
```

L’appelant doit fournir la longueur réelle du message. Une valeur fixe de 64
risque de lire au-delà d’un tampon plus court ou de tronquer un message plus long.
