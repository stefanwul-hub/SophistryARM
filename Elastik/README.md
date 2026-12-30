# Elastik 1 — portage ARM64 en cours, ELA031

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA031 relie le cœur spectral classique au rééchantillonneur et à la gestion des tampons en flux. Les **23 séquences, 1 495 appels et 369 260 valeurs PCM** concordent bit à bit avec les instructions i386 dans le banc, sur x86‑64, ARM64 sous QEMU et ASan+UBSan. Les 24 configurations initiales couvrent les seuils de fréquence et les trois modes de qualité. L’installateur fourni est de nouveau disponible et ses empreintes sont vérifiées. [Notes et reproduction ELA031](analysis/ELA031-notes.md) · [Preuves](evidence/ELA031)

Le périmètre couvre les rapports fixes, le mode de phase par défaut et le traitement mono/stéréo. Le raccordement au rendu hors ligne, les autres modes, les changements à chaud, le cache des sons transformés, la synchronisation hôte et l’intégration Cocoa/AU restent à terminer. **Aucun composant AU installable n’est disponible.** [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA031](Elastik-ELA031-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur original reste privé. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
