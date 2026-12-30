# Elastik 1 — portage ARM64 en cours, ELA033

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA033 fournit au plan d’échantillon la clé originale du cache de rendu : chemin, mode, tempo arrondi, hauteur et extension. Les **122 séquences / 130 appels** concordent avec l’i386 sur x86‑64, ARM64/QEMU et ASan+UBSan. Six cas vérifient le raccordement au lecteur GNFA/WAVE et au plan ; les 65 références de préparation précédentes gardent leurs résultats. [Notes et reproduction ELA033](analysis/ELA033-notes.md) · [Preuves](evidence/ELA033)

Le rendu classique hors ligne et sa relecture restent ceux d’ELA032. La file des rendus, les notifications, le remplacement dans le mapping actif, les autres processeurs et l’intégration AU/macOS restent à terminer. **Aucun composant AU installable n’est disponible.** [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA033](Elastik-ELA033-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur original reste privé. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
