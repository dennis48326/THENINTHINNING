#!/bin/bash
# tomatch.sh [more pad lines..]: start the game with pad file and play it into an exhibition (Red Sox at Angels); a saved
# profile is loaded by the game itself. The first pitch comes ~75 s after the start.
cd "$(dirname "$0")/.."
analysis/play.sh start; sleep 9
analysis/play.sh do start wait:3000 start wait:3000 start wait:3000 start wait:9000 start wait:5000 a wait:4000 a wait:3500 a wait:3500 a wait:3500 a wait:3500 start wait:8000 a wait:4000 a wait:4000 a wait:4000 a wait:4000 a wait:3000 "$@"
