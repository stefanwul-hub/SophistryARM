# Elastik 1 — portage ARM64 en cours, ELA035

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA035 porte la gestion sérialisée des travaux de rendu en attente/en cours, leur partage entre mappings, les retraits et la notification de fin. Les **78 séquences / 1 077 transitions / 2 854 événements** concordent avec l’i386 sur x86‑64, ARM64/QEMU et ASan+UBSan. La chaîne file → moteur classique → notification → mapping → relecture conserve aussi les empreintes des **16 rendus et 12 relectures** d’ELA032 sur ces trois configurations. [Notes et reproduction ELA035](analysis/ELA035-notes.md) · [Preuves](evidence/ELA035)

Les tables GN, le stockage/éviction du cache, les clients de fichier et la livraison des notifications restent des services hôtes. Leur intégration native, les autres processeurs, les voix déjà actives et l’intégration AU/macOS restent à terminer. **Aucun composant AU installable n’est disponible.** [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA035](Elastik-ELA035-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur original reste privé. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
