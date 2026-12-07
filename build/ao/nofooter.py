import io, sys
p='build/ao/msg.txt'
s=io.open(p,encoding='utf-8',newline='').read()
for marker in ('\U0001F916 Generated with Codebuff','Co-Authored-By: Codebuff'):
    i=s.find(marker)
    if i!=-1: s=s[:i]
io.open(p,'w',encoding='utf-8',newline='').write(s.rstrip()+'\n')
