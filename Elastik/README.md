# Elastik 1 — portage ARM64 en cours, ELA037

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA037 ajoute l’écriture WAVE et les fichiers réels du cache. Les **130 séquences du writer** et **44 séquences d’écriture/réouverture** concordent avec l’i386 sur x86‑64, ARM64/QEMU et ASan+UBSan. Le parcours moteur classique → fichier sur disque → cache → mapping → voix conserve les empreintes des **15 rendus non vides et 12 relectures** d’ELA032 sur ces trois configurations. Les fichiers trop courts refusés par le lecteur original sont testés séparément. [Notes et reproduction ELA037](analysis/ELA037-notes.md) · [Preuves](evidence/ELA037)

L’index persistant et les services GN complets, les autres processeurs, les voix déjà actives et l’intégration AU/macOS restent à terminer. Les fichiers rouverts utilisent un snapshot encodé en mémoire ; le streaming asynchrone reste à intégrer. **Aucun composant AU installable n’est disponible.** [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA037](Elastik-ELA037-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur original reste privé. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
