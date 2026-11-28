@echo off
"C:\Program Files\Git\bin\bash.exe" -c "cd '/d/Actual Project Files/Project Nirqoba' && git filter-branch -f --msg-filter '/c/Users/USER/filter_msg.sh' 7e14653..HEAD"