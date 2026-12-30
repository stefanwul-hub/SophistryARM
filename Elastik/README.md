# Elastik 1 — portage ARM64 en cours, ELA039

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA039 porte les centres de notifications et raccorde `renderingReady` au mapping. Les **75 séquences** concordent avec l’i386 sur x86‑64, ARM64/QEMU et ASan+UBSan. Les tests de threads transportent **2 304 messages de travail et 2 changements**, avec contrôle de l’ordre, du thread destinataire et de la propriété des données. Les **15 rendus classiques non vides et 12 relectures** d’ELA032 restent identiques après rendu dans un vrai worker, écriture WAVE, mise en file et livraison au thread propriétaire. [Notes et reproduction ELA039](analysis/ELA039-notes.md) · [Preuves](evidence/ELA039)

Le registre de threads et la boucle principale macOS, les services natifs de fichiers/clients, les autres processeurs, les voix déjà actives et l’intégration AU restent à terminer. Le banc pompe explicitement les notifications ; aucun hôte Audio Unit n’est testé ici. **Aucun composant AU installable n’est disponible.** [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA039](Elastik-ELA039-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur original reste privé. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
