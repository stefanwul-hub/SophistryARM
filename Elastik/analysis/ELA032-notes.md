# ELA032 — rendu classique hors ligne et relecture dans une voix

30 décembre 2026. Référence Elastik 1.5.2.3 i386, SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`. L’installateur fourni est disponible, vérifié et conservé dans `reference/` privé. [Checkpoint précédent](ELA031-notes.md)

## Raccordement

[render_classic_program_sample](../src/OriginalClassicSampleProcessor.h) relie le plan ELA025, le worker ELA026 et le processeur ELA031. La fabrique originale `0x22f910` utilise les sélecteurs 2/3 pour les qualités classiques 0/1, via `0x27f65a`. Le backend appartient à l’appel de rendu ; le résultat conserve son PCM et son lecteur indépendamment de ce backend.

Le slot virtuel `0x18` utilisé par le worker mène à `0x290906`. Cette variante quantifie le produit durée × hauteur au pas pair, puis recalcule la hauteur comme `(1 / durée) × produit_quantifié`, avec les arrondis float32 originaux. Elle conserve ainsi la durée demandée. Le setter `0x2906f4` d’ELA031 conserve la hauteur et ajuste la durée. L’API [ElasticClassicStream](../src/OriginalElasticStream.h) propose maintenant les deux initialisations, sans changement à chaud. Le plan de l’appelant reste const ; la hauteur ajustée appartient au processeur.

L’API hors ligne accepte les seuls sélecteurs 2/3 et la plage de fréquence originale de la fabrique, 11 025..384 000 Hz, après conversion float32. Elle reprend la gestion des erreurs du worker. Les sources du worker, du calcul du plan, du cœur spectral, de ses trames, du FFT et du rééchantillonneur ne sont pas modifiées.

## Vérification

Le banc exécute la restauration du programme synthétique, le vrai worker `0x1c4930`, la fabrique, ses proxys virtuels, le setter de hauteur, le DSP complet et le fondu final. Il ne lie aucun faux processeur. Les services GN, la lecture source et l’écriture mémoire restent des liaisons du banc ; les échantillons source sont des données numériques déterministes à la frontière du lecteur de fichier. La relecture passe par les routines originales de la voix directe.

Les **16 séquences / 38 479 trames rendues / 75 228 valeurs PCM / 12 relectures** concordent bit à bit sur x86‑64, ARM64/QEMU et ASan+UBSan. Elles couvrent les deux sélecteurs, des sources mono/stéréo de 0 à 8 193 trames, hauteur, tempo, remplissage final et fondu. Douze contrôles natifs vérifient les sélecteurs non pris en charge, les fréquences invalides, les rapports hors plage et la source indisponible.

Certains rendus originaux sont légèrement plus courts que la longueur demandée : le worker s’arrête après sa première vidange partielle. Le port conserve ces résultats et distingue `expected_frames` du nombre de trames réellement disponibles. Le détail par cas figure dans les rapports et dans [verification.json](../evidence/ELA032/verification.json). Le banc n’ajoute pas de silence pour masquer ces différences.

Huit séquences supplémentaires exécutent directement `0x290906` et comparent les compteurs, rapports, historiques, tableaux spectraux, tampons en attente et sorties : **172 appels et 58 077 068 octets**. Les trois qualités, les bornes de hauteur et de produit, des blocs impairs et les entrées fragmentées sont couverts. Les dix-neuf rejets du banc de flux passent aussi. Les 23 séquences ELA031 repassent par rejeu sur le nouveau build x86‑64.

Deux objets Mach-O ARM64 compilent et leurs en-têtes `MH_OBJECT` sont vérifiés. Sept fonctions sont sélectionnées dans Ghidra, dont quatre proxys nouvellement décompilés ; total 672 fonctions distinctes analysées. [Rapports](../evidence/ELA032) · [Analyse C/ASM](ELA032-original-classic-worker-decompiled.zip)

## Reproduction

```sh
python3 scripts/build_planar_sum_probe.py --kind classic-render --output work/ClassicRenderProbe
python3 scripts/compare_original_classic_sample_render.py reference/Elastik.i386 work/ClassicRenderProbe \
  --output work/classic-render.json
python3 scripts/build_planar_sum_probe.py --kind elastic-stream --output work/ElasticStreamProbe
python3 scripts/validate_elastic_pitch_quantization.py reference/Elastik.i386 work/ElasticStreamProbe \
  --output work/pitch-quantization.json
```

Les deux comparateurs acceptent les builds ARM64 et ASan+UBSan en options pour partager une seule exécution i386 par fixture. Les rapports de rendu contiennent les entrées synthétiques exactes ; les réponses sont vérifiées par taille et SHA-256 lors d’un rejeu sans le binaire original :

```sh
python3 scripts/replay_saved_classic_sample_render.py evidence/ELA032/classic-render-host.json \
  work/ClassicRenderProbe --platform local --output work/classic-render-replay.json
python3 scripts/replay_saved_elastic_stream.py evidence/ELA032/pitch-quantization-host.json \
  work/ElasticStreamProbe --platform local --output work/pitch-quantization-replay.json
```

Le cache actif, le remplacement des fichiers dans les mappings et les voix, les autres sélecteurs, les changements à chaud, le mode alternatif, la synchronisation hôte et les bindings AU/Cocoa restent à terminer. Les tests ne valident ni la concurrence, ni les services macOS, ni le rappel de projets. Aucun composant AU installable n’est fourni.
