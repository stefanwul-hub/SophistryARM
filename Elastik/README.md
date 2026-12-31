# Elastik 1 — portage ARM64 en cours, ELA041

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA041 relie les clients de fichiers partagés aux mappings et aux voix directes. Les **60 séquences de remplacement** et les **38 séquences de lecture pendant les changements de fichier** concordent avec l’i386. Les **31 contrôles natifs** vérifient le partage et la propriété sur de vrais WAVE. Les **15 rendus classiques non vides et 12 relectures** gardent leurs empreintes avec les clients effectivement acquis par le mapping. Vérifications sur x86‑64, ARM64/QEMU et ASan+UBSan. [Notes et reproduction ELA041](analysis/ELA041-notes.md) · [Preuves](evidence/ELA041)

Le registre et l’ordonnancement des workers, la boucle principale macOS et la fermeture des lecteurs hôtes, les banques réelles, les autres processeurs et l’intégration AU restent à terminer. Le timer du cache et les notifications sont encore pompés explicitement. Les raccourcissements de boucles traversantes pouvant générer un compte négatif dans l’original sont refusés avant écriture. **Aucun composant AU installable n’est disponible.** [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA041](Elastik-ELA041-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur original reste privé. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
