import json,sys,urllib.request,pathlib
name=sys.argv[1]; args=json.loads(sys.argv[2])
req=urllib.request.Request('http://127.0.0.1:13337/mcp',data=json.dumps({'jsonrpc':'2.0','id':1,'method':'tools/call','params':{'name':name,'arguments':args}}).encode(),headers={'Content-Type':'application/json'})
with urllib.request.urlopen(req,timeout=40) as r: out=json.load(r)
result=out.get('result',{}); data=result.get('structuredContent',result)
pathlib.Path(__file__).with_name('last-'+name+'.json').write_text(json.dumps(data,ensure_ascii=False,indent=2),encoding='utf-8')
print(data.get('code',json.dumps(data,ensure_ascii=False,indent=2)))
