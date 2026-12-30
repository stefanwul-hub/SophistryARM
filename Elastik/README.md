# Elastik 1 — portage ARM64 en cours, ELA034

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA034 porte la sélection du fichier source ou rendu dans le mapping, l’état d’attente et le traitement de `renderingReady`, avec recalcul des bornes de boucle. Les **114 séquences / 705 transitions / 1 395 événements** concordent avec l’i386 sur x86‑64, ARM64/QEMU et ASan+UBSan. [Notes et reproduction ELA034](analysis/ELA034-notes.md) · [Preuves](evidence/ELA034)

Les clés de cache d’ELA033 et le rendu classique d’ELA032 restent disponibles. La file des rendus, les services natifs de fichier/cache/notifications, les autres processeurs et l’intégration AU/macOS restent à terminer. **Aucun composant AU installable n’est disponible.** [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA034](Elastik-ELA034-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur original reste privé. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
