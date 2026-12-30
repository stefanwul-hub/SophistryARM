# Elastik 1 — portage ARM64 en cours, ELA038

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA038 retrouve les rendus WAVE présents sur disque en reconstruisant l’index comme l’original. Les **58 séquences de scan/changement de dossier/vidage** concordent avec l’i386 sur x86‑64, ARM64/QEMU et ASan+UBSan. Les tests vérifient aussi la reprise entre **deux processus distincts**. Un cache et un mapping neufs retrouvent les **15 rendus classiques non vides et 12 relectures** d’ELA032 sans relancer le rendu. [Notes et reproduction ELA038](analysis/ELA038-notes.md) · [Preuves](evidence/ELA038)

Le parcours de démarrage original analysé reconstruit l’index depuis les fichiers ; il ne recharge pas d’index sérialisé distinct. Les services GN complets, le streaming asynchrone, les autres processeurs, les voix déjà actives et l’intégration AU/macOS restent à terminer. **Aucun composant AU installable n’est disponible.** [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA038](Elastik-ELA038-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur original reste privé. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
