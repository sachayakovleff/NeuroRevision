# NeuroRevision

Application de révision de flashcards en C++20 / Qt 6, compatible Windows et macOS.

## v13 — Mises à jour de production

La v13 intègre le téléchargement et l'installation des versions ultérieures après confirmation. Chaque lancement normal recherche la dernière version publique sur GitHub en arrière-plan. Sans connexion ou en cas d'erreur de vérification, la version installée continue de fonctionner. Les cartes, images, dates de révision et niveaux de maîtrise restent dans la même base SQLite. Après acceptation, le paquet adapté à l'architecture est téléchargé, vérifié (HTTPS, taille, SHA-256 fournie par GitHub), puis un assistant séparé attend la fermeture de l'application, installe la version et la redémarre.

**Important :** le code de la v12 ne contient pas encore ce mécanisme. Il faut donc installer manuellement une première version v13 produite par le workflow. Une compilation locale sans dépôt de publication configuré n'effectue aucune requête réseau. Les mises à jour ne demandent ni jeton ni authentification aux utilisateurs.

### Configuration GitHub (une seule fois)

Conserver le dépôt des sources **privé**, et créer un second dépôt **public**, nommé par exemple `NeuroRevision-Releases`, initialisé avec un README. Seuls les paquets et leurs sommes de contrôle sont publiés dans ce second dépôt ; pas les sources privées, les cartes, la base ou les documents de cours.

Avec GitHub CLI, depuis le dépôt privé déjà lié à GitHub :

```powershell
$owner = gh api user --jq .login
gh repo create "$owner/NeuroRevision-Releases" --public --add-readme
gh variable set UPDATE_REPOSITORY --body "$owner/NeuroRevision-Releases"
```

Si le dépôt public existe déjà, ne répète pas la commande de création ; configure simplement la variable. Si les dépôts sont dans une organisation, remplacer `$owner` par son nom. Cette variable n'est pas secrète : elle sera intégrée à l'exécutable.

Créer un **fine-grained personal access token** depuis https://github.com/settings/personal-access-tokens/new :

- Resource owner : propriétaire du dépôt public.
- Repository access : **Only select repositories**, sélectionner uniquement le dépôt public de publication.
- Repository permissions : **Contents: Read and write**. Metadata: Read est normalement automatique.
- Choisir une expiration adaptée. Le jeton devra être renouvelé à expiration.
- Ne pas attribuer de droits au dépôt de sources privé ni communiquer le jeton à qui que ce soit.

Ajouter le jeton aux secrets Actions du dépôt **privé**, depuis ce dernier dans PowerShell :

```powershell
gh secret set RELEASE_TOKEN
```

Coller le jeton lorsque GitHub CLI le demande. Il est stocké comme secret Actions, utilisé uniquement dans le job de publication ; il n'est jamais intégré à l'application, aux artefacts ou au dépôt public.

Autre méthode : paramètres du dépôt privé → Secrets and variables → Actions. Ajouter la variable `UPDATE_REPOSITORY` et le secret `RELEASE_TOKEN`.

### Installer la v13 et publier les versions

Copier TOUS les fichiers de l'archive dans le projet existant au lieu de recréer le dépôt, y compris le dossier `.github`, `packaging` et `scripts`. Garder ton `make.ps1` local. Vérifier les fichiers avant le commit :

```powershell
git status
git add CMakeLists.txt src packaging scripts package.ps1 package-macos.sh .github/workflows/package.yml README.md .gitignore
git commit -m "NeuroRevision v13 - mises a jour"
git push origin main
```

Chaque push sur `main` lance les trois compilations Windows/macOS. Le numéro de production est `13.0.<numero du workflow GitHub>`, par exemple `13.0.17`. Le workflow prépare ce numéro dans sa copie des sources, sans modifier ou pousser `main`. Les autres branches ne publient pas. Une exécution manuelle sur main reste possible :

```powershell
gh workflow run package.yml --ref main
gh run watch
```

Le job `publish` n'est exécuté qu'après la réussite des trois paquets. Il recalcule les SHA-256 et vérifie que le ZIP Windows, le Setup Windows et les deux DMG sont tous présents. Il crée ensuite une release brouillon et y dépose ces seuls paquets avant de la rendre publique. Une version déjà publiée n'est pas écrasée ; en cas d'échec, la précédente release reste utilisable. Les builds sont sérialisés ; GitHub peut coalescer des builds en attente lorsque plusieurs pushes arrivent rapidement, afin de livrer la dernière production. Les dépôts privés consomment les quotas Actions.

Première installation : télécharger le bon installateur dans **Releases** du dépôt public et installer la v13 (Windows, macOS Apple Silicon ou Intel). Pour tester ensuite la mise à jour sans modifier les fonctionnalités, après cette première installation :

```powershell
git commit --allow-empty -m "Test mise a jour v13"
git push origin main
```

Une fois la nouvelle release publiée, fermer puis lancer l'ancienne v13. Elle doit proposer la nouvelle version. Accepter et vérifier le redémarrage, la nouvelle version affichée et la présence des cartes. Tester également refus, absence de réseau, échec de téléchargement et, si possible, chaque format natif sur un ordinateur propre.

### Comportement des mises à jour

- Windows installé via Setup : lance silencieusement le nouvel installateur per-user, sans redémarrage du système, puis relance NeuroRevision. Inno Setup garde son identifiant et son dossier d'installation.
- Windows portable v13 : marqueur et manifeste de fichiers ajoutés à l'archive. Le programme sauvegarde les fichiers gérés avant leur remplacement et tente un retour arrière si une copie échoue ; les fichiers non gérés ne sont pas supprimés. Une collision avec un fichier non géré annule la mise à jour.
- macOS : télécharge le DMG déjà vérifié, le monte en lecture seule, vérifie le bundle (identifiant, version, architecture, signature ad hoc), copie et valide la nouvelle application avant de remplacer l'ancienne. Une erreur de déplacement ou de relance déclenche une tentative de restauration. L'application doit être dans un dossier accessible en écriture au compte courant ; un programme lancé depuis un DMG ou un dossier non modifiable propose un téléchargement manuel. Aucun sudo et aucun contournement de Gatekeeper.
- Les mises à jour n'envoient jamais la base SQLite à GitHub. L'appel réseau contient le dépôt de releases et l'identité/version de l'application, pas les données de révision. Si une version est refusée, elle est proposée de nouveau au prochain lancement.
- Les versions sont comparées numériquement et les versions plus anciennes ne sont jamais installées automatiquement. En cas de mise à jour échouée, le dossier temporaire conserve les journaux et éventuellement les sauvegardes. Une relance avec `--skip-update` évite une boucle sur le même lancement.
- Sécurité : le dépôt public et son compte de publication sont la racine de confiance. La somme SHA-256 vient de la réponse HTTPS de GitHub, pas d'une signature cryptographique indépendante. Protéger ce compte et le secret (2FA, droits minimaux, expiration). Les installateurs restent non signés Authenticode et les bundles macOS signés ad hoc, non notariés. Les systèmes peuvent avertir ou bloquer : ne pas désactiver les protections. Pour une diffusion large ou une chaîne d'approvisionnement plus robuste, prévoir signature et notarisation indépendantes.
- La compilation de la v13 n'a pas été exécutée dans cet environnement (Qt et plateformes natives indisponibles). Les tests de publication sont simulés localement. Le contrôle `--check-installation` vérifie maintenant aussi qu'un backend TLS Qt est disponible. Ne publier en production qu'après validation complète de la chaîne et essai réel du passage d'une version à une autre.


## v12 — Distribution autonome Windows et macOS

La v12 garde toutes les fonctions de la v11.1. Elle ajoute la **fabrication des versions autonomes** : Qt, les plugins SQLite et images et les bibliothèques nécessaires sont livrés avec l'application. La personne qui reçoit le ZIP, l'installateur ou le DMG n'a plus à installer Qt, CMake, GCC ou un environnement de développement. Une connexion Internet n'est pas nécessaire pour installer ou utiliser les packages déjà construits.

**Mise à jour de ton projet :** ferme l'application, décompresse l'archive et copie tous les fichiers de cette version dans ton projet existant (notamment `CMakeLists.txt`, `src`, `packaging`, `package.ps1`, `package-macos.sh` et éventuellement `.github`). Garde ton éventuel `make.ps1` personnel. Tu peux toujours l'utiliser pour développer. Les nouvelles commandes de distribution utilisent un dossier de compilation séparé, `build-dist`, et écrivent dans `dist`.

### 1. Windows (x64) : produire une version portable

Depuis PowerShell à la racine du projet, en utilisant Qt MinGW et CMake déjà installés :

```powershell
.\package.ps1
```

Le script reconnaît notamment ton kit Qt 6.12.1 et son compilateur MinGW 15.1.0, et évite de mélanger ce dernier avec le compilateur MSYS2. Pour préciser manuellement les chemins :

```powershell
.\package.ps1 -QtRoot "C:\Qt\6.12.1\mingw_64" -MinGWRoot "C:\Qt\Tools\mingw1510_64"
```

Le fichier produit est `dist/NeuroRevision-12.0.0-windows-x64.zip`. Destinataire : extraire **tout** le ZIP dans un dossier, puis lancer `NeuroRevision.exe`. Ne pas déplacer l'EXE seul hors de ce dossier. Le fichier `.sha256` permet de vérifier l'intégrité de l'archive.

### 2. Windows : produire aussi un installateur

Sur le PC constructeur uniquement, installer **Inno Setup 6.3 ou ultérieur** depuis https://jrsoftware.org/isinfo.php.

```powershell
.\package.ps1 -Installer
```

Le script fabrique le ZIP portable et `dist/NeuroRevision-12.0.0-windows-x64-Setup.exe`. L'installateur est en français, installe l'application pour l'utilisateur courant (sans droits administrateur requis par le programme d'installation), crée le raccourci du menu Démarrer et propose un raccourci sur le bureau. Il permet de désinstaller l'application sans supprimer les cartes. Une nouvelle installation utilise le même identifiant Inno Setup. Fermer NeuroRevision avant sa mise à niveau.

Si Inno Setup est installé ailleurs, ajouter `-ISCCPath "C:\chemin\ISCC.exe"`.

### 3. macOS : produire le DMG natif

Sur un Mac constructeur, installer les outils Xcode et un kit Qt 6.5+ compatible avec l'architecture du Mac, et CMake 3.25+ (par exemple avec Homebrew) :

```bash
xcode-select --install
brew install qt cmake
bash ./package-macos.sh
```

Avec Qt installé autrement :

```bash
bash ./package-macos.sh --qt-root "$HOME/Qt/6.x.x/macos"
```

(remplacer `6.x.x` par la version réelle). Le DMG autonome est dans `dist/NeuroRevision-12.0.0-macos-arm64.dmg` sur Apple Silicon, ou `dist/NeuroRevision-12.0.0-macos-x86_64.dmg` sur Intel. Ce ne sont pas des binaires universels : utiliser le package correspondant au Mac. Le macOS minimum dépend du kit Qt et du SDK choisi à la compilation.

Destinataire : ouvrir le DMG, glisser NeuroRevision dans Applications, éjecter le DMG, puis lancer l'application. Aucun outil de développement n'est nécessaire sur son Mac.

### 4. Génération Windows et Mac depuis un PC Windows

Le fichier `.github/workflows/package.yml` propose une compilation sur des machines GitHub Actions (Windows x64, macOS Apple Silicon et macOS Intel), sans avoir besoin de posséder un Mac.

1. Déposer les **sources** dans un dépôt GitHub, incluant le dossier caché `.github`. Ne pas y publier ta base SQLite ni tes fichiers de cours privés.
2. Dans GitHub, ouvrir **Actions → Build NeuroRevision installers → Run workflow** (activer Actions si besoin).
3. Attendre la fin des trois jobs et télécharger les fichiers dans **Artifacts**, puis décompresser les archives GitHub ; elles contiennent les installateurs et leurs sommes SHA-256.

Le workflow est uniquement manuel. Il ne publie pas de release et n'active aucun système de mise à jour automatique. Pour un dépôt privé, vérifier les quotas et éventuels frais GitHub Actions avant de lancer les jobs. Les kits utilisés par le workflow peuvent différer de ton Qt local (Windows : Qt 6.8.3 avec le MinGW associé ; macOS : Qt Homebrew). Le workflow est fourni mais n'a pas été exécuté ici.

### Données, tests et distribution

- Les flashcards, leur maîtrise et les échéances restent dans le dossier de données de l'utilisateur géré par Qt. La v12 ne change ni le nom d'application Qt ni le schéma SQLite. Recompiler, remplacer les fichiers du programme ou désinstaller l'application avec l'installateur fourni ne supprime pas les données. Une sauvegarde de la base fermée reste recommandée avant tout changement de version.
- Le ZIP portable contient le logiciel, **pas** ta bibliothèque personnelle. Une nouvelle machine démarre avec une bibliothèque vide ; importer les CSV ou transférer séparément une sauvegarde de la base (application fermée) pour retrouver tes données.
- Les scripts vérifient les plugins nécessaires et exécutent `--check-installation` en environnement nettoyé : démarrage Qt, requête SQLite dans une base en mémoire et encodage/décodage PNG et JPEG. Cette option ne modifie pas les données personnelles. Le test doit réussir avant la création du paquet. En cas d'environnement de compilation sans interface graphique, `-SkipSmokeTest` ou `--skip-smoke-test` est disponible, mais il faut alors tester le résultat sur une machine propre.
- Les installateurs Windows ne sont pas signés Authenticode. Les bundles macOS sont signés ad hoc, **pas** avec un certificat Developer ID ni notariés par Apple. SmartScreen ou Gatekeeper peuvent avertir ou bloquer la première ouverture d'un programme téléchargé. Pour une distribution sans ces avertissements liés à la provenance, utiliser les procédures officielles de signature (et notarisation sur macOS), et ne pas désactiver les protections du système.
- Les scripts sont des outils de génération ; les binaires Windows et macOS n'ont pas été compilés ni installés dans l'environnement de livraison de ce code. Tester chacun des paquets natifs sur un ordinateur qui ne possède pas Qt avant de le transmettre.
- Avant redistribution de Qt et des bibliothèques de runtime, vérifier les conditions de licence de ton kit, garder les notices/licences requises et fournir l'accès aux sources correspondantes selon leurs obligations. Le fichier `packaging/THIRD_PARTY_NOTICES.txt` sert de point de départ.
- Pas de mise à jour automatique : pour le moment, tu génères puis distribues les nouvelles versions manuellement.


## Correctif v11.1 — compteur d'identifiants

- Si la bibliothèque contient encore au moins une carte, les identifiants existants restent inchangés ; les numéros libérés ne sont pas réattribués.
- Lorsque la dernière carte est supprimée, le compteur redémarre à 1. Le compteur et la suppression sont modifiés dans la même transaction SQLite. Une éventuelle session de révision de l'ancienne bibliothèque est terminée.
- Une bibliothèque déjà vide au démarrage (à la suite d'une suppression avec une ancienne version) bénéficie également du correctif.
- Les cartes présentes lors de la mise à jour ne sont pas renumérotées. Leur maîtrise, leurs dates et leurs images sont conservées.

Ferme NeuroRevision, remplace le dossier `src` par celui de cette version, puis lance `.\make.ps1`.

## Mise à jour v11 — identifiants, répétition espacée et images

Ferme l'application, sauvegarde si possible la base locale, remplace le dossier `src` par celui de cette version et lance `.\make.ps1`. Aucun module Qt supplémentaire n'est requis. La migration SQLite ajoute les colonnes d'échéance et d'illustrations sans supprimer ni renuméroter les cartes ni modifier leur maîtrise. Les anciennes cartes sont toutes disponibles tant qu'elles n'ont pas reçu leur première échéance v11.

### Numéro permanent

La colonne **N°**, à gauche dans Mes flashcards, affiche l'identifiant SQLite existant. Ce numéro ne change pas lorsque tu tries, modifies ou supprimes d'autres cartes. Les numéros supprimés ne sont pas réattribués tant que la bibliothèque contient encore des cartes ; une fois vide, le compteur repart à 1 (v11.1). Le numéro de la carte courante est également visible pendant la révision. La colonne **Prochaine révision** est triable.

### Notation et répétition espacée

La maîtrise est bornée entre 0 et 4. Après avoir révélé la réponse :

| Réponse | Maîtrise | Prochaine échéance |
|---|---|---|
| Je savais | +1 (max 4) | Selon le **nouveau** niveau : 1, 3, 7 ou 14 jours pour 1, 2, 3 ou 4. |
| Partiellement | Inchangée | Dans 24 heures. |
| Je ne savais pas | −1 si niveau 4 ; −2 sinon (min 0) | Dans 10 minutes. |

Les délais sont comptés à partir de la réponse, et l'échéance est enregistrée en UTC dans la base ; elle est affichée dans le fuseau local. La carte ne revient pas automatiquement dans la même session, mais peut être reprise dans une nouvelle session lorsqu'elle est due. Le mode **À réviser maintenant** (par défaut) inclut les cartes nouvelles/non planifiées et les échéances arrivées à terme. Le mode **Toutes les cartes (libre)** permet une révision anticipée, avec mise à jour normale de l'échéance. Le nombre disponible est visible dans la vue d'ensemble, la configuration, les statistiques et l'écran de révision. Tous les filtres et la limite maximum restent utilisables. Les cartes dues sont prioritaires, puis la maîtrise faible et l'échéance ancienne.

### Illustrations

Dans Ajouter ou Modifier, les deux champs facultatifs **Image de la question** et **Image de la réponse** permettent de choisir (PNG, JPG, BMP, WebP si supporté par le kit Qt) ou retirer des fichiers. Les textes de question et de réponse restent obligatoires. Les images sont incorporées en PNG à SQLite, redimensionnées à 1600 px maximum sur le plus grand côté (fichier d'entrée limité à 20 Mo). Tu peux supprimer le fichier original après sauvegarde. L'image de réponse reste cachée jusqu'à « Révéler la réponse ». Clique sur une image pendant la révision pour l'agrandir et faire défiler ses détails.

**CSV :** les fichiers de 4, 5 ou 6 colonnes restent compatibles. Pour inclure des illustrations, le format facultatif à huit colonnes est :

```csv
question;reponse;difficulte;categorie;sous_categorie;cours;image_question;image_reponse
"Quel lobe est indiqué ?";"Le lobe temporal";Facile;Neuropsychologie;Neuroanatomie;CM1;images/lobe.png;images/correction.png
```

Les chemins sont relatifs au dossier du CSV (les chemins absolus fonctionnent aussi) ; un champ vide signifie aucune illustration. Les exports contenant des images incluent leurs données PNG en texte `base64:` dans les 8 colonnes, et peuvent être réimportés sans fichiers séparés. Les exports sans images conservent 6 colonnes. Comme auparavant, l’export CSV ne sauvegarde pas les ID, la maîtrise ni les échéances : pour cela, garder une sauvegarde de la base SQLite à application fermée.

L'import d'une carte textuellement identique peut compléter une illustration absente et les cours, sans réinitialiser la progression. Une illustration différente sur un côté déjà illustré est considérée distincte ; le CSV ne supprime pas les images existantes. Pour modifier une carte, même lorsqu'elle est illustrée, privilégie « Modifier ».



### Vérifications techniques

Le test autonome `tests/review_schedule_test.cpp` couvre les 15 transitions possibles de maîtrise, les bornes et les délais. Il peut être exécuté sans Qt : `g++ -std=c++20 tests/review_schedule_test.cpp -o review_schedule_test`, puis lancer l'exécutable. Les requêtes SQLite de migration, insertion, mise à jour et lecture des images et des échéances ont été vérifiées sur une copie de test de 577 cartes. Le projet graphique complet n'a pas été compilé dans cet environnement (Qt de développement absent).

## Mise à jour v10 — sélection des cours et limite mémorisée

- Dans **Cours / PDF**, chaque cours est un bouton multisélectionnable, sans case à cocher. Clique sur un bouton pour l'activer (violet) ou le désactiver (gris). La recherche, le compteur, la sélection globale et la grille qui s'adapte à la largeur restent disponibles.
- La limite de la session configurée et l'état de l'option « Limiter à » sont mémorisés à la fermeture de la fenêtre, même avec Annuler. Ils sont restaurés à la prochaine ouverture, y compris après un redémarrage de l'application.
- Le maximum demandé reste inchangé si les filtres correspondent à moins de cartes ou si la bibliothèque rétrécit. Le nombre de cartes effectivement retenues est toujours limité aux cartes disponibles. La réinitialisation des filtres ne modifie pas cette préférence.
- Les modes de lancement rapide et configuration avancée restent indépendants. Les catégories et sous-catégories conservent leur présentation précédente.

Pour mettre à jour : ferme l'application, remplace le dossier `src` de ton projet par celui de cette version et lance `.\make.ps1`. Les données SQLite et le format CSV ne changent pas.

## Mise à jour v9 — configuration des sessions repensée

La fenêtre « Configurer une session » utilise maintenant une disposition compacte, redimensionnable, avec :

- Difficulté et maîtrise sous forme de boutons multisélectionnables, toujours visibles ; « Aucun » permet de vider un groupe et « Tous » de le recocher.
- Trois onglets : **Cours / PDF**, **Catégories**, **Sous-catégories**, avec nombre d'options cochées dans chaque onglet, recherche et boutons Tout cocher / Tout décocher.
- Les identifiants courts des PDF sont présentés en grille ; les noms plus longs restent dans une liste. Seule la liste de l'onglet actif défile.
- Les choix cochés restent actifs quand on change d'onglet ou qu'une recherche masque des lignes.
- « Réinitialiser les filtres » recoche tous les critères et efface les recherches, sans modifier la limite de la session.
- Résumé en bas : cartes qui correspondent aux critères, cartes dans la session et cartes hors session. La limite est à côté du bouton de lancement, lequel affiche le nombre exact de cartes prévues.
- Les cartes sans catégorie ou sans source peuvent désormais être sélectionnées explicitement. Les sources multiples sont toujours combinées par OU, les familles de critères par ET.

Pour installer : ferme l'application, remplace le dossier `src` de ton projet par celui de cette version, puis utilise ton script `.\make.ps1`. Aucun changement du CSV ni de la base de données.

## Mise à jour v8 — compteur et limite des sessions

Ferme l’application, remplace le dossier `src` dans ton projet puis recompile avec `.\make.ps1`. Le CSV et la base de données restent compatibles.

- **Configurer une session** : les compteurs se recalculent immédiatement quand tu modifies les filtres (cours, difficulté, maîtrise, catégorie et sous-catégorie). Ils affichent le nombre total de cartes dans la bibliothèque, celles qui correspondent aux critères, celles retenues dans la session et celles hors session. Les compteurs et la limite restent visibles pendant le défilement.
- **Limiter la session à** : coche cette option et saisis le nombre maximal voulu. Décoche-la pour prendre toutes les cartes qui correspondent aux critères. La configuration avancée propose 20 cartes par défaut (ou moins si la bibliothèque en contient moins), et le lancement rapide est sans limite par défaut. Les deux modes peuvent être configurés indépendamment.
- **Révision** : une barre fixe en bas de l’écran affiche les cartes révisées, le nombre total de cartes de la session, celles qui restent et le numéro de la carte courante. Une carte compte comme révisée après avoir cliqué sur « Je savais » ou « Je ne savais pas », pas simplement après avoir révélé sa réponse.
- Le nombre prévu est toujours le minimum entre les cartes disponibles et la limite choisie. Le tri par priorité de maîtrise et ancienneté est conservé. Une sélection vide ne peut pas être lancée. Supprimer une carte encore à réviser la retire de la session ; les cartes déjà traitées restent comptées dans son historique.

## Mise à jour v7 — sélection et suppression groupée

Ferme l’application, remplace le dossier `src` dans ton projet puis recompile avec ton script `.\make.ps1`. Aucun changement du CSV ni de la structure de la base de données.

Dans **Mes flashcards** :

- Clic : sélectionner une carte.
- Ctrl + clic : ajouter ou retirer une carte de la sélection (Commande + clic sous macOS).
- Maj + clic : sélectionner toutes les cartes entre deux lignes, dans l’ordre de tri affiché.
- Ctrl + A (Commande + A sous macOS) ou **Tout sélectionner** : sélectionner toutes les cartes.
- **Supprimer** ou la touche Suppr lorsque le tableau a le focus : supprimer les cartes sélectionnées après confirmation du nombre, avec Annuler/Non par défaut. La suppression se fait en une seule transaction SQLite : en cas d’erreur, rien du groupe n’est supprimé.
- **Modifier** reste disponible uniquement lorsqu’une seule carte est sélectionnée.

## Mise à jour v6 — cours et PDF

1. Ferme NeuroRevision.
2. Copie le dossier `src` de cette version dans ton projet existant, en remplaçant les fichiers. Garde ton script `make.ps1` et ton dossier de compilation.
3. Recompile avec `.\make.ps1` (Windows) ou tes commandes CMake habituelles (macOS).
4. Lance NeuroRevision, puis importe le CSV actualisé dans **Mes flashcards**.

Les cartes déjà présentes à l’identique (même question, réponse, difficulté, catégorie et sous-catégorie) reçoivent leurs nouveaux cours sans perdre leur maîtrise. Les tags existants sont fusionnés. Les cartes modifiées depuis le premier import peuvent être considérées comme de nouvelles cartes : dans ce cas, renseigne leur cours manuellement plutôt que de réimporter un doublon. Le compteur d’import distingue les cartes nouvelles, enrichies et inchangées.

**Configurer une session** permet de cocher un ou plusieurs PDF. Une carte commune à deux PDF est incluse une seule fois si l’un des deux est coché. Le filtre Cours / PDF est combiné aux autres critères. Les cartes sans source restent utilisables via « (Sans cours) ». La source est aussi visible dans Mes flashcards et dans le texte de la carte en révision.

## Fonctionnalités incluses

- Interface graphique avec tableau de bord, bibliothèque, révision et statistiques.
- Création, modification et suppression de cartes.
- Import et export CSV (UTF-8, séparateur `;`, champs entre guillemets si nécessaire).
- Difficultés : Facile, Moyen, Difficile, Spécifique.
- Classement hiérarchique : catégorie (cours / matière) et sous-catégorie (chapitre / thème).
- Maîtrise de 0 à 4 : bonne réponse +1, réponse partielle neutre, échec −1 au niveau 4 sinon −2 (minimum 0).
- Progression persistante dans une base SQLite locale.
- Sélection des cartes de révision selon les difficultés, maîtrises, catégories, sous-catégories et cours/PDF.
- Interface redimensionnable, défilement et colonnes redimensionnables.

## Format CSV

Pour un CSV sans images, la première ligne doit contenir ces colonnes (dans cet ordre). Le format v11 à 8 colonnes est décrit plus haut :

```csv
question;reponse;difficulte;categorie;sous_categorie;cours
"Quel est le rôle de l'hippocampe ?";"Consolidation de la mémoire";"Facile";"Neuropsychologie";"Mémoire";CM6
"Définir l'agnosie";"Trouble de reconnaissance";"Moyen";"Neuropsychologie";"Perception";CM2, TD2
```

Valeurs acceptées pour `difficulte` : `Facile`, `Moyen`, `Difficile`, `Spécifique`.
Le champ `sous_categorie` (chapitre) est obligatoire pour les cartes Spécifiques. Les anciens CSV à 4 colonnes (`question;reponse;difficulte;chapitre`) et à 5 colonnes (sans cours) restent importables. Le champ `cours` est facultatif pour une carte manuelle. Pour plusieurs sources, utilise une virgule : `CM2, TD2`. Le séparateur des colonnes reste le point-virgule.

## Compilation - Windows

Prérequis :
- Qt 6 (modules Widgets et SQL)
- Le compilateur correspondant au kit Qt installé (MinGW ou MSVC)
- CMake 3.25 ou plus récent

Exemple avec le kit MinGW installé via Qt :

```powershell
$env:Path = "C:/Qt/Tools/mingw1510_64/bin;C:/Qt/6.12.1/mingw_64/bin;$env:Path"
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_PREFIX_PATH="C:/Qt/6.12.1/mingw_64"
cmake --build build
```

Adapte les chemins à ta version de Qt et à ton compilateur. L'exécutable sera dans `build/NeuroRevision.exe`.

## Compilation - macOS

Prérequis :
- Xcode et ses Command Line Tools
- Qt 6 (Widgets et SQL)
- CMake

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH="$HOME/Qt/6.x.x/macos"
cmake --build build --config Release
open build/NeuroRevision.app
```

Le chemin de Qt dépend de la version et du dossier choisi à l'installation.

## Important : Windows et macOS

Le code source est commun, mais il faut compiler une fois sur Windows pour produire l'application Windows et une fois sur macOS pour produire l'application macOS. Un binaire Windows ne peut pas être exécuté directement sur macOS, et inversement.

## Données

La base de données est créée automatiquement dans le dossier de données utilisateur de NeuroRevision. Elle n'est pas placée dans le dossier du programme : les mises à jour ne l'effacent donc pas.

Pour transférer les cartes entre machines, utilise Exporter CSV puis Importer CSV. La progression de maîtrise reste locale à chaque installation (une sauvegarde SQLite pourra être ajoutée dans une évolution future).

## Pistes d'évolution

- Sauvegarde/restauration complète de la base.
- Recherche et filtres avancés dans la bibliothèque.
- Révision espacée avec dates d'échéance.
- Tests automatisés et packaging signé.


La base SQLite existante est migrée automatiquement et conserve les cartes ainsi que leur progression.
