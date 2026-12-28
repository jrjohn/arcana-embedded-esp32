// Jenkinsfile — multibranch pipeline for arcana-embedded-esp32 (ESP32 firmware build)
// Adapted from legacy esp32-app-pipeline single-branch job.
//
// Key differences from the legacy XML-embedded script:
//   * `checkout scm` (no hardcoded branch=main)         — supports every branch + every PR
//   * `pollSCM` trigger removed                         — multibranch + GitHub webhook drive triggers
//   * `dir("${env.PROJECTS_DIR}/arcana-embedded-esp32")` removed — multibranch uses workspace root
//   * `Arch Qube Metrics` gated `when { branch 'main' }` — main-only metrics push
//   * Post-build messages include branch/PR context
//
// Blocking CI gates (hardened 2026-05-28, mirrors arcana-android PR #11 / arcana-cloud-go):
//   * Unit tests are blocking — Dockerfile.test runs ctest WITHOUT `|| true`, so a test
//     failure aborts `docker compose build` and fails the Test Coverage stage.
//   * SonarQube quality gate is POLLED via API (ce/task -> qualitygates/project_status);
//     build fails if gate != OK. No sonar.pullrequest.* params (Community Build rejects them).
//   * Architecture Qube uses docker create + tar | docker cp (NOT `-v $(pwd):/project`, which
//     is empty under DinD because the Jenkins workspace is a named volume) at --threshold 90.

pipeline {
    agent any

    options {
        // Full clean idf.py firmware rebuild alone is ~25-29 min; the now-blocking
        // arch-qube source scan + SonarQube quality-gate poll add a few more, so 30 min
        // was too tight (last build was 28.6 min). Raise headroom to avoid timeout aborts.
        timeout(time: 45, unit: 'MINUTES')
        buildDiscarder(logRotator(numToKeepStr: '10', artifactNumToKeepStr: '1'))
        // PR builds: a newer push aborts the older build (frees executors + locks; Renovate PRs stacked 5 builds 2026-12-09).
        // main / release branches: abortPrevious=false -> queue, never cut a release/sign/push midway.
        disableConcurrentBuilds(abortPrevious: env.CHANGE_ID != null)
        timestamps()
    }

    environment {
        APP_NAME = "esp32-app"
        VERSION  = "1.0.0"
    }

    stages {
        stage("Checkout") {
            steps {
                checkout scm
                sh 'git log -1 --oneline'
                script {
                    echo "Branch: ${env.BRANCH_NAME ?: 'unknown'}"
                    echo "PR: ${env.CHANGE_ID ?: 'no'} (target: ${env.CHANGE_TARGET ?: 'n/a'})"
                }
            }
        }

        stage("Cleanup Old Images") {
            // Disk-hygiene sweep (mirrors arcana-cloud-go). esp32 firmware + test images
            // are heavy multi-stage builds that leave dangling layers; without per-pipeline
            // pruning these pile up on /data and have tripped the Built-In Node disk cutoff
            // + SonarQube ES flood-stage watermark. `|| true` on purpose — cleanup must never
            // fail the build. (esp32 has no registry build- tags, so that branch is a no-op.)
            steps {
                sh '''
                    # Remove dangling/unused images to free disk space
                    docker image prune -f || true
                    # Keep only last 3 build-tagged images for this app (no-op unless tagged)
                    docker images --format '{{.Repository}}:{{.Tag}}' \
                        | grep "${APP_NAME}.*build-" \
                        | sort -t- -k2 -rn \
                        | tail -n +4 \
                        | xargs -r docker rmi 2>/dev/null || true
                    # Stop leftover test containers from prior/aborted builds
                    docker compose -f docker-compose.test.yml down \
                        --remove-orphans 2>/dev/null || true
                '''
            }
        }

        stage("Pull Build Image") {
            // Pre-warm the EXACT image docker-compose.ci.yml builds from. Pulling a different
            // tag here was a hang risk (build #12 stalled ~45 min on an uncached multi-GB
            // pull) and a disk sink: after Renovate bumped the compose file to v6.0.3 (#22),
            // this line still pulled v6.0.2, so every build kept a second, unused 15 GB IDF
            // image on the CI host. The tag is now read from the compose file, so a Renovate
            // bump there can no longer leave this stage behind (it drifted twice).
            steps {
                sh '''
                    IMG=$(grep -oE 'image:[[:space:]]*espressif/idf:[^[:space:]"]+' docker-compose.ci.yml | head -1 | sed -E 's/image:[[:space:]]*//')
                    if [ -z "$IMG" ]; then
                        echo "no espressif/idf image found in docker-compose.ci.yml" >&2
                        exit 1
                    fi
                    echo "pre-warming $IMG (from docker-compose.ci.yml)"
                    docker pull "$IMG"
                '''
            }
        }

        stage("Build Firmware") {
            steps {
                // Jenkins is running inside a container; the host docker daemon
                // sees a different path for our workspace. Translate the container
                // $WORKSPACE to its host path so compose `${PROJECT_PATH}:/project`
                // mounts the real files instead of a docker-auto-created empty dir.
                //
                // Derive the host-side jenkins_home from THIS container's own mount
                // table rather than hardcoding it. A previous hardcoded mapping
                // (/data/docker/volumes/devops_jenkins_home/_data) silently broke
                // when jenkins_home was migrated to a host bind mount, leaving
                // /project empty -> "CMakeLists.txt not found in project directory".
                // Reading .Source keeps this correct across future home migrations.
                sh '''
                    JHOME_HOST=$(docker inspect "$(hostname)" --format '{{ range .Mounts }}{{ if eq .Destination "/var/jenkins_home" }}{{ .Source }}{{ end }}{{ end }}')
                    [ -n "$JHOME_HOST" ] || { echo "Could not resolve host path for /var/jenkins_home"; exit 1; }
                    HOST_WS="$JHOME_HOST/${WORKSPACE#/var/jenkins_home/}"
                    echo "Container WORKSPACE=$WORKSPACE"
                    echo "Host PROJECT_PATH=$HOST_WS"
                    # The IDF container runs as root and writes managed_components/ and build/ into the
                    # bind-mounted workspace. Root-owned files there make the NEXT build's checkout fail
                    # with "Failed to delete workspace" (main red 5x in a row, 2026-11-14). Hand every
                    # file back to the Jenkins user on the way out, whether the build passed or not.
                    JUID=$(id -u); JGID=$(id -g)
                    C="esp32-build-$(printf '%s' "${BRANCH_NAME}-${BUILD_NUMBER}" | tr -c 'A-Za-z0-9_.-' '-')"
                    trap 'docker rm -fv "$C" >/dev/null 2>&1; PROJECT_PATH="$HOST_WS" docker compose -f docker-compose.ci.yml run --rm --no-deps --entrypoint chown esp32-build -R "$JUID:$JGID" /project || true' EXIT
                    # sh skips the EXIT trap when Jenkins stops the step (abort, timeout): make TERM a normal exit
                    trap 'exit 143' TERM INT HUP
                    PROJECT_PATH="$HOST_WS" docker compose -f docker-compose.ci.yml run --rm --name "$C" esp32-build
                '''
            }
        }

        stage("RAM Budget") {
            // Static internal RAM (.data+.bss) per target vs tools/ram-budget.conf, plus the
            // task-watchdog panic switch in the built sdkconfig (AGENTS.md R10/R11). Runs in the
            // same IDF image as the build (needs esp_idf_size); reads build/ from the workspace.
            steps {
                sh '''
                    JHOME_HOST=$(docker inspect "$(hostname)" --format '{{ range .Mounts }}{{ if eq .Destination "/var/jenkins_home" }}{{ .Source }}{{ end }}{{ end }}')
                    [ -n "$JHOME_HOST" ] || { echo "Could not resolve host path for /var/jenkins_home"; exit 1; }
                    HOST_WS="$JHOME_HOST/${WORKSPACE#/var/jenkins_home/}"
                    PROJECT_PATH="$HOST_WS" docker compose -f docker-compose.ci.yml run --rm --no-deps \
                        --entrypoint bash esp32-build -c '. $IDF_PATH/export.sh >/dev/null && tools/ram-budget.sh build'
                '''
            }
        }

        stage("Test Coverage") {
            steps {
                sh '''
                    set -e
                    # Unit tests run inside `docker compose build` (Dockerfile.test runs ctest
                    # WITHOUT `|| true`), so a failing test aborts the image build and fails
                    # this stage — the unit-test gate is now real (it was swallowed before).
                    # Branch in the name: BUILD_NUMBER restarts at 1 on every branch, so concurrent builds of
                    # two branches shared this name and one's `docker rm -f` removed the other's container.
                    TEST_CTR="esp32-test-runner-$(printf '%s' "${BRANCH_NAME}-${BUILD_NUMBER}" | tr -c 'A-Za-z0-9_.-' '-')"
                    trap 'docker rm -fv "$TEST_CTR" >/dev/null 2>&1 || true' EXIT
                    trap 'exit 143' TERM INT HUP
                    docker rm -fv "$TEST_CTR" 2>/dev/null || true
                    docker compose -f docker-compose.test.yml build
                    # `run test` is a no-op echo; its only purpose is to spawn a container we
                    # can docker cp coverage out of (DinD-safe — no host bind mount).
                    docker compose -f docker-compose.test.yml run --name "$TEST_CTR" test
                    rm -rf ./coverage.xml ./coverage.info
                    docker cp "$TEST_CTR":/workspace/coverage.xml ./coverage.xml
                    docker cp "$TEST_CTR":/workspace/coverage.info ./coverage.info
                    docker rm -fv "$TEST_CTR" 2>/dev/null || true
                    ls -lh coverage.xml coverage.info
                '''
            }
        }

        stage("SonarQube Analysis") {
            steps {
                withSonarQubeEnv('SonarQube') {
                    sh "sonar-scanner -Dsonar.projectKey=esp32-app -Dsonar.scm.disabled=true"
                    // Poll the SonarQube quality gate via API and fail the build if it is
                    // not OK. Community Build has no webhook waitForQualityGate(), so we read
                    // the ceTaskId from report-task.txt, wait for analysis, then check status.
                    sh '''
                        set -e
                        # Not in the log, and to curl through stdin: arguments are visible to other processes.
                        set +x
                        TOKEN="${SONAR_AUTH_TOKEN:-$SONAR_TOKEN}"
                        RT=.scannerwork/report-task.txt
                        [ -f "$RT" ] || { echo "report-task.txt missing"; exit 1; }
                        CE_TASK_ID=$(grep '^ceTaskId=' "$RT" | cut -d= -f2-)
                        ANALYSIS_ID=""
                        for i in $(seq 1 60); do
                            RESP=$(printf 'user = "%s:"\\n' "$TOKEN" | curl -s -K - "$SONAR_HOST_URL/api/ce/task?id=$CE_TASK_ID")
                            ST=$(echo "$RESP" | grep -o '"status":"[A-Z_]*"' | head -1 | cut -d'"' -f4)
                            echo "  CE status: ${ST:-?} (try $i)"
                            if [ "$ST" = "SUCCESS" ]; then ANALYSIS_ID=$(echo "$RESP" | grep -o '"analysisId":"[^"]*"' | head -1 | cut -d'"' -f4); break;
                            elif [ "$ST" = "FAILED" ] || [ "$ST" = "CANCELED" ]; then echo "CE $ST"; exit 1; fi
                            sleep 5
                        done
                        [ -n "$ANALYSIS_ID" ] || { echo "CE timeout"; exit 1; }
                        GATE=$(printf 'user = "%s:"\\n' "$TOKEN" | curl -s -K - "$SONAR_HOST_URL/api/qualitygates/project_status?analysisId=$ANALYSIS_ID")
                        GST=$(echo "$GATE" | grep -o '"status":"[A-Z]*"' | head -1 | cut -d'"' -f4)
                        echo "Quality gate: ${GST:-UNKNOWN}"
                        if [ "$GST" != "OK" ]; then echo "$GATE"; exit 1; fi
                    '''
                }
            }
        }

        stage("Extract Artifacts") {
            steps {
                sh "rm -rf /tmp/esp32-app-firmware && mkdir -p /tmp/esp32-app-firmware"
                sh "cp build/mqtt5.bin /tmp/esp32-app-firmware/ || echo no-bin"
                sh "cp build/bootloader/bootloader.bin /tmp/esp32-app-firmware/ || echo no-bootloader"
                sh "cp build/partition_table/partition-table.bin /tmp/esp32-app-firmware/ || echo no-partition"
                sh "ls -la /tmp/esp32-app-firmware/"
            }
        }

        stage("Safe Qube") {
            // safe-qube (jrjohn/arcana-safe-qube): secrets, dependency CVEs, container/IaC config and
            // Arcana rules. BLOCKING MODE (P3): critical = build fails; below threshold only = UNSTABLE;
            // the report is archived either way. Same DinD-safe shape as Architecture Qube below.
            steps {
                withCredentials([usernamePassword(credentialsId: 'github-credentials', usernameVariable: 'SQ_GH_USER', passwordVariable: 'GITHUB_TOKEN')]) {
                script {
                    def sqRc = sh(returnStatus: true, script: """
                        SQ="arcana-safe-qube-\$(printf '%s' "\${BRANCH_NAME}-\${BUILD_NUMBER}" | tr -c 'A-Za-z0-9_.-' '-')"
                        trap 'docker rm -fv "\$SQ" >/dev/null 2>&1 || true' EXIT
                        trap 'exit 143' TERM INT HUP
                        docker rm -fv "\$SQ" 2>/dev/null || true
                        # Pinned in tools/safe-qube.version; NO :latest fallback (an unpinned image would
                        # change the verdict without a commit here).
                        SQ_IMG="arcana.boo/arcana/safe-qube:\$(tr -d '[:space:]' < tools/safe-qube.version)"
                        docker image inspect "\$SQ_IMG" >/dev/null 2>&1 || docker pull -q "\$SQ_IMG" >/dev/null \\
                            || { echo "\$SQ_IMG not pullable — NOT a pass"; exit 1; }
                        docker create --name "\$SQ" -v /src -v /output "\$SQ_IMG" \\
                            scan /src --framework embedded-esp32 --ci --format json,markdown,sarif,pr-comment -o /output >/dev/null
                        tar --exclude=./.git --exclude=./target --exclude=./node_modules --exclude=./build \\
                            --exclude=./.gradle --exclude=./coverage --exclude=./.scannerwork \\
                            --exclude=./arch-qube-reports --exclude=./safe-qube-reports \\
                            -C . -cf - . | docker cp - "\$SQ":/src
                        set +e
                        docker start -a "\$SQ"
                        SQ_RC=\$?
                        set -e
                        mkdir -p safe-qube-reports
                        docker cp "\$SQ":/output/. safe-qube-reports/ 2>/dev/null || true
                        # PR builds: one summary comment on the PR (edited on each build). Token via env NAME only.
                        if [ -n "\${CHANGE_ID:-}" ]; then
                            SQ_REPO=\$(printf '%s' "\${CHANGE_URL:-}" | sed -E 's#https://github.com/([^/]+/[^/]+)/pull/.*#\\1#')
                            docker run --rm -e GITHUB_TOKEN --volumes-from "\$SQ" "\$SQ_IMG" \\
                                pr-comment /output/safe-qube-pr-comment.md --repo "\$SQ_REPO" --pr "\$CHANGE_ID" || true
                        fi
                        exit \$SQ_RC
                    """)
                    archiveArtifacts artifacts: 'safe-qube-reports/**', allowEmptyArchive: true
                    // BLOCKING (P3): a critical finding, or a scan that could not run, fails the build;
                    // below threshold without a critical is a warning (UNSTABLE). Exit codes: safe-qube 0.6.0.
                    if (sqRc == 3) {
                        // stage-only warning: a build marked UNSTABLE is reported to GitHub as a FAILED check
                        catchError(buildResult: 'SUCCESS', stageResult: 'UNSTABLE') {
                            error('safe-qube: below threshold (no critical) — see safe-qube-reports')
                        }
                    } else if (sqRc != 0) {
                        error("safe-qube: critical finding or scan failure (exit ${sqRc}) — see safe-qube-reports")
                    }
                }
                }
            }
        }

        stage("Architecture Qube") {
            steps {
                // Blocking architecture gate at --threshold 90. The old `-v $(pwd):/project`
                // bind mount is empty under DinD (the Jenkins workspace is a named volume the
                // host daemon sees at a different path), so arch-qube scanned nothing. Instead
                // create the container with anonymous volumes and stream the source in via
                // `tar | docker cp`, then copy the report out. `--ci` exits non-zero if < 90.
                sh '''
                    # Branch in the name: BUILD_NUMBER restarts at 1 on every branch, so two branches building
                    # at once used the same name and one's `docker rm -f` deleted the other's container
                    # (arcana-ios PR-14/PR-15, 2026-09-30: "destination ...:/src must be a directory").
                    AQ="arcana-arch-qube-esp32-$(printf '%s' "${BRANCH_NAME}-${BUILD_NUMBER}" | tr -c 'A-Za-z0-9_.-' '-')"
                    trap 'docker rm -fv "$AQ" >/dev/null 2>&1 || true' EXIT
                    trap 'exit 143' TERM INT HUP
                    docker rm -fv "$AQ" 2>/dev/null || true
                    # Same pinned image as tools/arch-check.sh (tools/arch-qube.version).
                    AQ_IMAGE=$(bash tools/arch-qube-image.sh)
                    echo "arch-qube image: $AQ_IMAGE"
                    docker create --name "$AQ" --network devops_default \
                        -v /src -v /output \
                        "$AQ_IMAGE" \
                        scan /src --framework esp32 --no-ai --ci \
                        --format json,markdown -o /output --threshold 90 || exit 1
                    tar --exclude=./.git --exclude=./arch-qube-reports -C . -cf - . \
                        | docker cp - "$AQ":/src || exit 1
                    docker start -a "$AQ"
                    AQ_RC=$?
                    mkdir -p arch-qube-reports
                    docker cp "$AQ":/output/. arch-qube-reports/ 2>/dev/null || true
                    docker rm -fv "$AQ" 2>/dev/null || true
                    exit $AQ_RC
                '''
            }
        }

        stage("Arch Qube Metrics") {
            // Metrics script writes to shared report dir, only run for main.
            when { branch 'main' }
            steps {
                catchError(buildResult: 'SUCCESS', stageResult: 'SUCCESS') {
                    sh "bash /data/projects/_scripts/arch-qube-metrics.sh \$(pwd) arcana-embedded-esp32 || true"
                }
            }
        }
    }

    post {
        success { echo "Pipeline SUCCESS - embedded-esp32 branch=${env.BRANCH_NAME ?: '?'} pr=${env.CHANGE_ID ?: 'no'}" }
        failure { echo "Pipeline FAILED - branch=${env.BRANCH_NAME ?: '?'} pr=${env.CHANGE_ID ?: 'no'}" }
        always  { echo "Build number ${BUILD_NUMBER} done" }
    }
}
