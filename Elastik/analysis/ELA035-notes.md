# ELA035 — contrôleur des travaux et raccordement au moteur classique

30 décembre 2026. Référence i386 Elastik 1.5.2.3, SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

## Politique portée

[OriginalRenderJobController](../src/OriginalRenderJobController.h) reproduit les transitions de `0x7a7d8` (demande), `0x7a71a` (attachement), `0x7a5f0` / `0x7a544` (retrait), `0x7a8da` (dispatch) et `0x7b216` (fin), ainsi que l’ajout/retrait d’observateur de `0x1c532a` / `0x1c537a`. Il utilise le mapping d’ELA034 et capture le `ProgramSamplePreparation` d’ELA033 du premier demandeur.

Une recherche réussie renvoie directement le fichier. Sinon, le contrôleur normalise la clé par le service hôte, retire le mapping de ses anciens travaux, cherche d’abord dans les travaux actifs puis dans ceux en attente, et partage ou crée le travail. Un travail partagé conserve la source et le plan du premier demandeur, même après son retrait. Un travail en attente devenu vide est supprimé ; un travail actif devenu vide reste actif. Les nouvelles inscriptions changent l’état d’attente du mapping avec les rappels d’ELA034.

Le dispatch déplace chaque travail choisi de la table d’attente à la table active avant son exécution. La fin publie le résultat avant de retirer le travail actif, copie les observateurs puis poste `renderingReady` pour chacun. Le service peut terminer un travail immédiatement ou conserver son handle pour une fin ultérieure. Le port rejette les handles de travail nuls et les fins étrangères, prématurées ou répétées avant publication ; ces entrées ne font pas partie du domaine d’exécution normal comparé à l’original.

## Services encore liés

`RenderJobTable` est la frontière du stockage GN : recherche, ajout, retrait, snapshot des valeurs et première clé dans l’ordre fourni par le runtime. **Le contrôleur ne remplace pas l’ordre original par un ordre supposé.** Les tests fournissent trois ordres explicites aux deux implémentations : croissant, décroissant et ordre d’insertion. Le hachage, l’égalité et l’itération réels de GNDictionary restent à porter/relier. Les tables doivent être distinctes, cohérentes et appartenir au contrôleur ; elles contiennent des handles non nuls avec des clés cohérentes.

Les services hôtes fournissent aussi recherche du résultat, canonicalisation, chemin de sortie, exécution, publication et livraison des notifications. Le contrôleur est sérialisé ; les callbacks ne lèvent pas d’exception. Il ne porte pas les verrous, le transport asynchrone, l’écriture/éviction sur disque, les compteurs d’usage ou les clients de fichier GN. Les mappings doivent rester vivants jusqu’au retrait de toutes leurs inscriptions. Les voix déjà actives et les modes DSP autres que les sélecteurs classiques 2/3 restent à intégrer.

## Comparaison du contrôleur

Le banc exécute les huit fonctions originales de contrôle/observation, ainsi que la sélection, l’attente, le gestionnaire prêt et le remplacement de fichier d’ELA034. Il lie le stockage GN, les métadonnées et les services ci-dessus. La factory de travail capture le premier mapping puis appelle le véritable ajout d’observateur i386 par un trampoline ABI ; le calcul numérique du plan et le moteur ont été vérifiés séparément dans ELA025/ELA032. Le callback d’exécution de ce banc ne fait pas de DSP. [Sélection C/ASM existante](ELA035-original-render-jobs-decompiled.zip)

Les **78 séquences / 1 077 transitions / 2 854 événements / 944 224 octets par plateforme** concordent sur x86‑64, ARM64/QEMU et ASan+UBSan. Elles couvrent trois mappings et trois clés, dont une chaîne vide, le partage en attente/en cours, le dernier retrait, le changement de demande, la conservation de la première source, plusieurs travaux, le résultat absent, le cache disponible tardivement, l’éviction simulée, les angles distincts d’un même résultat et des séquences déterministes mélangées. Neuf contrôles natifs couvrent services/tables invalides et fins non admissibles sans mutation.

## Raccordement au vrai moteur classique

Le build `queued-classic-render` utilise le [banc classique](../tests/ProgramClassicRenderProbe.cpp) avec l’[adaptateur de chaîne](../tests/QueuedClassicRender.h). Celui-ci passe le plan et la source au mapping, constate le manque du cache, crée le travail en attente, le déplace en actif, appelle `render_classic_program_sample`, publie son `OpenedSample`, livre `renderingReady`, vérifie le fichier et les bornes du mapping, puis vérifie qu’un nouvel accès réutilise le résultat sans second rendu. Il s’agit de services de test sérialisés en mémoire.

Les sorties PCM et la relecture par voix des **16 rendus / 12 relectures / 335 868 octets** gardent les empreintes issues du véritable i386 en ELA032, sur les trois configurations. Ce rejeu n’exécute pas de nouveau le DSP i386 ; la comparaison du contrôleur, elle, exécute l’i386 durant ELA035. Le worker et le DSP spectral ne changent pas. Un objet Mach-O ARM64 `MH_OBJECT` compile. [Rapport complet et limites](../evidence/ELA035/verification.json)

Huit fonctions d’analyse déjà présentes dans ELA033 sont réunies ici sans nouvelle décompilation. Le total distinct reste 686. Le C décompilé reste indicatif pour les blocs partagés ; les instructions et les résultats exécutés font référence.

## Reproduction

```sh
python3 scripts/build_planar_sum_probe.py --kind render-jobs --output work/RenderJobControllerProbe
python3 scripts/compare_original_render_jobs.py reference/Elastik.i386 work/RenderJobControllerProbe \
  --output work/render-jobs.json
python3 scripts/build_planar_sum_probe.py --kind queued-classic-render --output work/QueuedClassicRenderProbe
python3 scripts/replay_saved_classic_sample_render.py evidence/ELA032/classic-render-host.json \
  work/QueuedClassicRenderProbe --platform local-through-render-jobs --output work/queued-classic-render.json
```

Le comparateur accepte les options ARM64 et ASan+UBSan. Le rejeu du contrôleur utilise uniquement la bibliothèque standard de Python et le programme compilé :

```sh
python3 scripts/replay_saved_render_jobs.py evidence/ELA035/render-jobs-host.json \
  work/RenderJobControllerProbe --platform local --output work/render-jobs-replay.json
```

La suite concrète concerne les services natifs du cache et des événements/fichiers, les entrées de vraies banques et les voix actives, puis les autres processeurs et l’AU. Aucun AU installable, exécution macOS ou rappel de projet Logic/Live n’est validé.
