# Elastik 1 — portage ARM64 en cours, ELA036

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA036 porte la politique du cache de rendu : chemins, recherche des fichiers, compteurs d’utilisation, quota et nettoyage. Les **89 séquences / 1 023 transitions / 1 599 événements** concordent avec l’i386 sur x86‑64, ARM64/QEMU et ASan+UBSan. La chaîne cache → file de rendus → moteur classique → notification → mapping → relecture conserve aussi les empreintes des **16 rendus et 12 relectures** d’ELA032 sur ces trois configurations. [Notes et reproduction ELA036](analysis/ELA036-notes.md) · [Preuves](evidence/ELA036)

Les tables/tri GN, les fichiers réels et leur index persistant, les clients de fichier et la livraison des événements restent des services hôtes. Leur intégration native, les autres processeurs, les voix déjà actives et l’intégration AU/macOS restent à terminer. **Aucun composant AU installable n’est disponible.** [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA036](Elastik-ELA036-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur original reste privé. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
