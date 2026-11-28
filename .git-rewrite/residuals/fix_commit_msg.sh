#!/bin/bash
# This script will be run for each commit during rebase
# It removes Codebuff trailers from the commit message

COMMIT_MSG_FILE="$1"

# Read the commit message
MSG=$(cat "$COMMIT_MSG_FILE")

# Remove the Codebuff lines
CLEAN_MSG=$(echo "$MSG" | sed '/Generated with Codebuff/d; /Co-Authored-By: Codebuff/d')

# Write back the cleaned message
echo "$CLEAN_MSG" > "$COMMIT_MSG_FILE"