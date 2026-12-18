

Table Officielle des Codes d'Erreur (0-17)

Code          Symbole                       Signification

0            SUCCESS                    Opération réussie.
1            ERR_GENERIC                Erreur système indéterminée.
2            ERR_NOT_FOUND              Ressource (fichier, processus) inexistante.
3            ERR_NO_DATA                Requête valide, mais aucune donnée retournée.
4            ERR_ACCESS                 Permission refusée (violation de segment).
5            ERR_OOM                    Out Of Memory (Mémoire insuffisante).
6            ERR_QUANTIZATION           Erreur de quantification (IA/Tensor).
7            ERR_DIM_MISMATCH           Incohérence des dimensions (IA/Tensor).
8            ERR_INVALID_OPCODE         Instruction VM non reconnue.
9            ERR_STACK_OVERFLOW         Dépassement de la pile (VM/App).
10           ERR_DIVIDE_BY_ZERO         Division par zéro.
11           ERR_SIGN_INVALID           Échec de la vérification de signature binaire.
12           ERR_DISK_FULL              Espace disque insuffisant (PhoenixFS).
13           ERR_TIMEOUT                Délai d'attente dépassé (Scheduler).
14           ERR_IRQ_LOCKED             Interruption verrouillée/masquée.
15           ERR_BAD_HEADER             En-tête PHX1 corrompu ou invalide.
16           ERR_PROCESS_TERMINATED     Tentative d'accès à un processus mort.
17           ERR_LOGIC_FAULT            Violation d'une règle métier (Moteur Prolog).