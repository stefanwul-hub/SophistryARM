# Elastik 1 — portage ARM64 en cours, ELA042

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA042 connecte le registre de threads et des workers de rendu persistants. Les **48 séquences de registre et de boucle worker** concordent avec l’i386. Les **35 contrôles natifs** vérifient deux calculs simultanés, les modifications de demandes pendant le rendu, la livraison sur le propriétaire et l’arrêt. Les **15 rendus classiques non vides et 12 relectures** gardent leurs empreintes avec ces workers, sans création ni attente de fin de thread par rendu. Vérifications sur x86‑64, ARM64/QEMU et ASan+UBSan. [Notes et reproduction ELA042](analysis/ELA042-notes.md) · [Preuves](evidence/ELA042)

La boucle principale macOS, les références/pools GN et la fermeture des lecteurs hôtes, les banques réelles, les processeurs restants dont le défaut 4 et l’intégration AU restent à terminer. Le timer du cache et les notifications principales sont encore pompés explicitement. Le contrôle de concurrence utilise des calculs liés ; le vrai DSP classique est vérifié séparément, avec un travail par fixture. **Aucun composant AU installable n’est disponible.** [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA042](Elastik-ELA042-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur original reste privé. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
