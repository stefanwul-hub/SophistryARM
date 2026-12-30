# Elastik 1 — portage ARM64 en cours, ELA030

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA030 rétablit le travail depuis le checkpoint ELA029 vérifié et ajoute un rejeu natif de ses résultats i386 archivés : **36 séquences et 1 750 896 valeurs PCM**. Les sources DSP sont conservées. L’installateur original doit être fourni de nouveau pour analyser et comparer les nouvelles routines. [Notes et reproduction ELA030](analysis/ELA030-notes.md) · [Preuves](evidence/ELA030)

Le mode alternatif de phase, les changements de paramètres, le wrapper classique et son raccordement au rééchantillonneur et à la boucle hors ligne, le cache des sons transformés, la synchronisation hôte et l’intégration Cocoa/AU restent à établir. Ce jalon est un checkpoint de développement. [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA030](Elastik-ELA030-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur de référence est conservé à part. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
