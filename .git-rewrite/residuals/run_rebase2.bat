@echo off
set GIT_SEQUENCE_EDITOR=/c/Users/USER/sequence_editor.sh
set GIT_EDITOR=/c/Users/USER/commit_msg_editor.sh
"C:\Program Files\Git\bin\bash.exe" -c "cd '/d/Actual Project Files/Project Nirqoba' && git rebase -i 7e14653"