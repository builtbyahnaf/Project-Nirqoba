#!/usr/bin/env python3
import sys

def message_callback(message):
    # Remove Codebuff lines from commit message
    lines = message.decode('utf-8').split('\n')
    filtered = []
    for line in lines:
        if line.startswith('Generated with Codebuff'):
            continue
        if line.startswith('Co-Authored-By: Codebuff'):
            continue
        filtered.append(line)
    return '\n'.join(filtered).encode('utf-8')

if __name__ == '__main__':
    # This will be called by git-filter-repo
    pass