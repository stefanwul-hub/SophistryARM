# Elastik 1 — portage ARM64 en cours, ELA026

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA026 raccorde la boucle de rendu hors ligne, le fondu final et la lecture du résultat en mémoire par une voix. **130 séquences** concordent avec l’i386 à l’aide d’un processeur déterministe fourni par le banc, notamment sur ARM64 sous QEMU. [Notes et reproduction ELA026](analysis/ELA026-notes.md) · [Preuves](evidence/ELA026)

Le processeur élastique interne, le cache des sons transformés, la synchronisation hôte et l’intégration Cocoa/AU restent à établir. Ce jalon est un checkpoint de développement. [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA026](Elastik-ELA026-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur de référence est conservé à part. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
