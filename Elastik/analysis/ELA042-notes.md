# ELA042 — registre des threads et workers de rendu persistants

31 décembre 2026. Référence : Elastik 1.5.2.3 i386, SHA‑256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

ELA042 connecte le registre de threads, les centres de notifications propres à chaque thread et des workers persistants au contrôleur de rendu classique. Le propriétaire peut modifier les demandes pendant le calcul ; les résultats restent livrés par sa file de notifications. Aucun AU installable ni rappel de projet Logic/Live n’est validé.

## Ordre original retrouvé

`0x7acfa` demande le nombre de processeurs à `0x40f88`, puis crée autant de workers détachés avec `0x40c76`. La fonction de comptage retourne le nombre disponible fourni par `host_info`, y compris zéro ; son repli en cas d’échec vaut un. Le test natif choisit explicitement deux workers. Le défaut portable utilise `std::thread::hardware_concurrency`, avec le même repli lorsque cette API ne fournit aucun nombre.

`0x7a826` effectue un rendu **sur le worker appelant**. Cette fonction ne crée pas un nouveau thread pour chaque travail. Après le calcul et son rappel de fin, elle vide le centre de notifications du thread courant. `0x7a8da` extrait chaque travail sous le verrou du contrôleur, le déplace dans la table active, puis libère ce verrou avant son exécution.

La boucle `0x7a988` conserve un qualificateur de pool pendant toute la vie du worker. Une itération traite les demandes en attente, vide les notifications locales, draine le pool et dort. Sa constante double est `0x3fb99999a0000000`, soit environ `0,10000000149` seconde. `0x40db8` la convertit en **100 millisecondes entières** pour l’appel système. La liaison native utilise cette même conversion. Une demande d’arrêt pendant l’itération ne supprime ni les travaux encore présents dans ce lot, ni les phases suivantes ; le drapeau est observé à la prochaine entrée de boucle. À la sortie, le worker retire son contexte. Le nettoyage applicatif original `0x7aa36` attend la disparition des workers détachés ; le natif possède des handles qu’il rejoint à l’arrêt.

## Registre et centres

[OriginalThreadRegistry](../src/OriginalThreadRegistry.h) reprend les 1 024 emplacements du registre : recherche par identité, premier trou libre, retrait de la première occurrence de l’objet et énumération dans l’ordre physique des emplacements actifs. Les champs d’identité natifs utilisent `uintptr_t`. Le centre de notifications est alloué seulement au premier accès.

Le chemin courant privilégie le TLS lorsqu’il est activé, sinon recherche ou crée le contexte. L’entrée d’un thread géré l’inscrit sans dédoublonner une ancienne occurrence, publie son état actif et le TLS avant le signal de démarrage, appelle sa fonction puis efface son état actif. Le retour de cette fonction ne retire pas seul l’enregistrement. Le nettoyage original retire une occurrence et libère centre/liste de pools, sans effacer le TLS : la sonde de politique conserve et compare ce cas de pointeur ancien.

[NotificationThreads](../src/NotificationThreads.h) fournit une liaison native avec attachements RAII, TLS de plateforme, centres partagés et verrou du registre. Les attachements imbriqués du même thread réutilisent son contexte ; le dernier retrait le nettoie et efface le TLS natif. Un retrait depuis un autre thread est refusé. La capacité épuisée renvoie un échec au lieu de reproduire le déréférencement nul original. Les objets/centres restent possédés pendant leur utilisation ; leurs derniers propriétaires sont libérés hors du verrou du registre.

La diffusion distribuée conserve ce verrou durant l’énumération des centres et les mises en file, conformément à `0x6ea52`. Elle le relâche avant la décision de réveil principal. Le propriétaire vide ensuite son centre ; les rappels s’exécutent hors du verrou du registre. Le banc utilise une condition variable et un vidage explicite, sans boucle principale macOS.

## Contrôleur et runtime

[RenderWorkers](../src/RenderWorkers.h) lance les workers une seule fois et attend leur inscription, sans attendre la fin d’un rendu. Chaque worker appelle le service de calcul directement, puis vide son centre après **chaque travail**, en plus du vidage après le lot. Il ne rejoint aucun thread par rendu. Les services de pool peuvent être fournis par un futur hôte GN ; en leur absence, les objets suivent la propriété C++ ordinaire. Le runtime d’autorelease GN n’est pas reconstruit.

`RenderJobController` protège désormais ses tables et listes d’observateurs. Demandes et détachements des mappings restent sur le propriétaire. Les workers extraient les travaux et publient leurs résultats. Le calcul se fait hors du verrou du contrôleur. La publication précède le retrait de la table active ; copie des observateurs et mise en file des messages ready ont lieu sous ce verrou, comme `0x7b216`. Un bref verrou supplémentaire revendique et valide la fin native avant publication, afin de refuser une fin répétée. Cette garde n’est pas présentée comme une trace de verrouillage originale identique.

L’hôte sérialise séparément ses services de cache et d’entrées/sorties. Il doit garder contrôleur, mappings et services vivants jusqu’à l’arrêt des workers. Le service `execute` effectue le rendu et sa fin sur le worker appelant, sans créer un autre thread ni attendre une livraison au propriétaire. Les mutations du registre de fichiers/mappings/voix suivent toujours le contrat de propriétaire d’ELA041.

## Vérification

| Série | Résultat par configuration |
| --- | --- |
| Registre/TLS et boucle worker i386 | 48 séquences : 28 de registre et 20 de boucle ; 1 886 transitions de registre, 8 375 événements, 1 544 956 octets normalisés concordants |
| Runtime avec threads système | 35 contrôles ; deux workers, deux calculs simultanés, trois travaux terminés et trois livraisons ready |
| Rendu classique avec workers persistants | 15 rendus non vides et 12 relectures de voix, 335 835 octets conformes aux empreintes i386 ELA032 |

Ces trois séries passent sur Linux x86‑64/GCC, Linux ARM64/Zig sous QEMU et x86‑64 ASan+UBSan. Six gardes complètent la sonde de politique. Le comparateur exécute les instructions originales du registre, du constructeur GNThread, de l’entrée gérée, du nettoyage, du centre paresseux, de la boucle worker, de la conversion de délai et du résultat CPU. Allocation/références GN, stockage TLS, identité pthread, sémaphore de démarrage, verrous d’initialisation et services de travail/notifications/pool restent liés. Cette sonde ne lance ni threads système i386 ni vrais pools GN.

Les 35 contrôles natifs utilisent de vrais threads. Deux calculs sont maintenus simultanément pendant que le propriétaire détache un mapping actif, ajoute un remplacement, partage un travail déjà actif et supprime le dernier observateur d’une demande encore en attente. L’arrêt est demandé avant de débloquer les calculs ; le troisième travail attendu termine aussi. Trois notifications locales sont vidées sur les workers après leurs travaux ; trois ready attendent le propriétaire. Deux producteurs supplémentaires envoient 128 messages, dans l’ordre de chaque producteur, pendant le pompage du propriétaire. Le total est de 131 demandes de réveil. Les services de calcul de ce test de concurrence sont liés ; ils ne sont pas des rendus DSP.

La chaîne `worker-classic-render` exécute, elle, le vrai DSP classique porté sur un worker persistant, écrit le WAVE, publie le cache et livre ready au propriétaire. Les deux workers restent vivants pendant cette livraison. Le scan, les nouveaux objets, la réutilisation sans second calcul, les deux clients acquis par le mapping et la lecture de voix sont conservés. Chaque fixture classique contient un travail DSP ; la simultanéité de deux calculs est contrôlée séparément. Le DSP i386 n’est pas réexécuté dans ce rejeu : ses empreintes proviennent d’ELA032. Le cas vide reste exclu selon le refus du vrai lecteur WAVE établi en ELA037.

Les régressions x86‑64 repassent : contrôleur ELA035, 78 séquences / 1 077 transitions / 944 224 octets ; notifications ELA039, 75 séquences / 1 092 transitions / 314 734 octets. Ces régressions utilisent les résultats originaux archivés. ASan+UBSan vérifient les défauts mémoire/UB couverts ; ils ne prouvent pas l’absence générale de courses.

[Vérification consolidée](../evidence/ELA042/verification.json) · [Commandes de compilation](../evidence/ELA042/build-commands.json). Six objets Mach‑O ARM64 compilent, avec en-têtes `MH_OBJECT` vérifiés. Aucun exécutable macOS ni AU n’est lié ou exécuté. L’[archive d’analyse](ELA042-original-thread-workers-decompiled.zip) contient C/ASM/audit des 28 fonctions sélectionnées, dont 18 nouvelles : **783 fonctions analysées**, distinct du nombre de fonctions portées et de l’achèvement du plugin. Les quatre petits getters sans FDE sont bornés explicitement jusqu’à leurs instructions de retour.

## Reproduction

Depuis `Elastik`, avec Python 3 et un compilateur C++17 :

```sh
python3 scripts/build_planar_sum_probe.py --kind thread-worker-policy --output work/ThreadWorkerPolicyProbe
python3 scripts/replay_saved_thread_worker.py evidence/ELA042/thread-worker-policy-host.json work/ThreadWorkerPolicyProbe --platform local --output work/thread-worker-policy.json
python3 scripts/build_planar_sum_probe.py --kind render-worker-runtime --output work/RenderWorkerRuntimeProbe
python3 scripts/verify_render_worker_runtime.py work/RenderWorkerRuntimeProbe --platform local --output work/render-worker-runtime.json
python3 scripts/build_planar_sum_probe.py --kind worker-classic-render --output work/WorkerClassicRenderProbe
python3 scripts/replay_saved_classic_sample_render.py evidence/ELA032/classic-render-host.json work/WorkerClassicRenderProbe --skip-empty --platform local --output work/worker-classic-render.json
```

Ces replays utilisent la bibliothèque standard de Python et les fixtures numériques publiques. Pour réexécuter la référence i386, fournir l’image épinglée en privé, installer `requirements-probe.txt` et employer `compare_original_thread_worker.py`.

Suite : liaison à une vraie boucle principale macOS pour réveils/notifications/timers, services de références/autorelease et fermeture des lecteurs GN avec leurs alias, banques réelles, processeurs restants et AU. Les sélecteurs 0/1/4/5, dont le défaut 4, restent à terminer. Les WAVE natifs possèdent encore leur snapshot encodé en RAM et le timer du cache est explicitement pompé. Le délai portable ne valide ni les priorités Mach ni les branches d’échec de son ordonnanceur. Aucun composant installable ou état de projet restauré n’est revendiqué.
