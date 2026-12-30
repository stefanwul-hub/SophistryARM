# Elastik 1 — portage ARM64 en cours, ELA032

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA032 relie le processeur classique au rendu hors ligne : hauteur et tempo, fin de flux, fondu final et échantillon PCM relu par une voix. Les **16 rendus / 38 479 trames et 12 relectures** concordent bit à bit avec la fabrique et le DSP i386 réels sur x86‑64, ARM64 sous QEMU et ASan+UBSan. Huit séquences supplémentaires comparent le PCM et les états de l’ajustement de hauteur. [Notes et reproduction ELA032](analysis/ELA032-notes.md) · [Preuves](evidence/ELA032)

Ce chemin prend en charge les sélecteurs classiques 2/3, le mode de phase par défaut et les rapports fixes. La publication du résultat dans le cache actif, les autres processeurs, les changements à chaud, la synchronisation hôte et l’intégration Cocoa/AU restent à terminer. **Aucun composant AU installable n’est disponible.** [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA032](Elastik-ELA032-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur original reste privé. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
