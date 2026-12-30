# ELA034 — fichier du mapping et notification de rendu

30 décembre 2026. Référence i386 Elastik 1.5.2.3, SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

## Comportement porté

[OriginalMappingSampleBinding](../src/OriginalMappingSampleBinding.h) reçoit un `ProgramSamplePreparation` d’ELA033 et les angles de début/fin du mapping. Il reproduit la politique de `0x14bcd4`, le changement d’attente de `0x14bb38` et le gestionnaire réel de `renderingReady`, `0x14bc5c`. Le choix d’un fichier recalcule les indices inclusifs d’après `0x14b252` : 0° et 360° ont leurs traitements particuliers, les boucles inversées sont conservées et des indices égaux déplacent la fin. Retirer le fichier conserve les anciens indices.

Une demande de rendu invalide la clé locale avant la recherche. Si le résultat manque, le fichier actif est retiré, sans notification `KeyMappingHasUpdatedSoundFile`. La lecture directe détache les travaux puis sélectionne la source ; elle conserve une ancienne clé non nulle. Un changement d’attente inscrit ou désinscrit le mapping, puis recherche cette clé et peut sélectionner un résultat disponible. Les rappels intermédiaires et les notifications répétées observés dans l’original sont conservés.

`renderingReady` n’appelle pas la méthode générale de mise à jour. Le gestionnaire quitte l’attente et cherche la clé courante. Une autre notification est ignorée ; une notification prête reçue hors attente est également ignorée. La réception générique d’une notification prête peut donc quitter l’attente même si le résultat de la clé courante n’est pas encore présent : les séquences de référence conservent aussi ce comportement.

## Frontières et limites

Les callbacks `MappingSampleServices` portent les demandes/retraits/recherches de rendu, l’inscription aux notifications, le remplacement des handles/clients de fichier et l’annonce du changement. Ils sont sérialisés par l’hôte. Le mapping conserve un `OpenedSample` possédé ; les services doivent retourner des fichiers initialisés. L’hôte doit détacher les travaux et notifications avant sa destruction. L’objet n’est ni copiable ni déplaçable pendant ces inscriptions.

Ce checkpoint porte la politique de sélection et les bornes, pas le contrôleur de travaux, les références GN, les compteurs d’usage du cache, la préparation des fenêtres des clients, le transport des notifications ni la concurrence. La sélection du fichier par une voix déjà active reste à intégrer. Le rendu classique hors ligne d’ELA032 et les clés d’ELA033 ne sont pas modifiés. Les plans invalides et angles hors 0..360/non finis sont rejetés avant changement d’état, à la frontière native.

## Vérification

Le comparateur exécute les corps i386 de `0x14bcd4`, `0x14bb38`, `0x14bc5c`, `0x14b252` et `0x14ad4e`. Les clés sont des jetons opaques `/A`, `/B` et chaîne vide ; leur construction a été vérifiée séparément dans ELA033. Allocation, références, chaînes GN, recherche de source, métadonnées de fichiers, demande/retrait/recherche de rendu, centre de notifications et opérations des clients restent liés au banc. Un trampoline ABI sans DSP permet au service de demande d’appeler le setter i386 original pendant son exécution. Le diagnostic d’indices égaux du client original est enregistré, sans implémenter son journal natif.

Les **114 séquences, 705 transitions, 1 395 événements et 274 884 octets par plateforme** concordent sur x86‑64, ARM64/QEMU et ASan+UBSan. Le banc couvre succès immédiat, attente, fin, répétition, signal sans résultat, changement de clé, retour direct, clé vide/absente, éviction simulée, sources nulles, fichiers de 0/1/513/1024 frames, boucles normales/inversées et séquences déterministes mélangées. Douze contrôles natifs vérifient les services manquants, les deux angles invalides et les plans invalides ; les rejets gardent l’état précédent. Un objet Mach-O ARM64 `MH_OBJECT` compile. [Rapport complet](../evidence/ELA034/verification.json)

Huit fonctions sont sélectionnées dans l’[archive C/ASM](ELA034-original-mapping-sample-decompiled.zip), dont trois nouvelles ; le total distinct analysé passe à 686. Le C décompilé reste indicatif : plusieurs routines rejoignent des blocs partagés hors de leur plage unwind. Les instructions et les résultats exécutés font référence.

## Reproduction

```sh
python3 scripts/build_planar_sum_probe.py --kind mapping-sample --output work/MappingSampleBindingProbe
python3 scripts/compare_original_mapping_sample.py reference/Elastik.i386 work/MappingSampleBindingProbe \
  --output work/mapping-sample.json
```

Le comparateur accepte aussi `--arm64-probe`, `--qemu`, `--arm64-output`, `--sanitized-probe` et `--sanitized-output`. Le rejeu des empreintes archivées n’exige ni Unicorn ni l’installateur :

```sh
python3 scripts/replay_saved_mapping_sample.py evidence/ELA034/mapping-sample-host.json \
  work/MappingSampleBindingProbe --platform local --output work/mapping-sample-replay.json
```

La suite concrète est le contrôleur des travaux en attente/en cours et la publication de leur résultat, raccordés au renderer classique et à ce mapping. Aucun AU installable, service macOS exécuté ou rappel de projet Logic/Live n’est validé.
