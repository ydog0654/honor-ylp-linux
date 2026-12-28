# SPDX-License-Identifier: GPL-2.0-only
import subprocess as sp
import sys

assert __debug__
def get(dt, node, key, typ='s'):
    return sp.check_output(['fdtget','-t',typ,dt,node,key],text=True).strip()


def check_dt(dt):
    edge = '/smp2p-adsp'
    dsp = '/soc@0/remoteproc@6800000'
    def cells(path, prop):
        return list(map(int,get(dt,path,prop,'u').split()))
    assert get(dt,edge,'status') == get(dt,dsp,'status') == 'okay'
    assert get(dt,'/smp2p-cdsp','status') == 'disabled'
    assert get(dt,edge,'compatible') == 'qcom,smp2p'
    assert cells(edge,'qcom,smem') == [443,429]
    assert cells(edge,'qcom,local-pid') == [0] and cells(edge,'qcom,remote-pid') == [2]
    irq = cells(edge,'interrupts-extended')
    assert irq[1:] == [3,2,1] and cells(edge,'mboxes') == irq[:3]
    parent, = cells(edge+'/slave-kernel','phandle')
    assert cells(dsp,'qcom,smem-states') == cells(edge+'/master-kernel','phandle')+[0]
    assert get(dt,dsp,'qcom,smem-state-names') == 'stop'
    irqs = cells(dsp,'interrupts-extended')
    names = get(dt,dsp,'interrupt-names').split()
    assert irqs[1:3] == [6,1] and names[0] == 'wdog'
    assert len(irqs) == 18 and len(names) == 6
    for name,bit in zip(('fatal','ready','handover','stop-ack','shutdown-ack'),(0,1,2,3,7)):
        i = names.index(name)*3
        assert irqs[i:i+3] == [parent,bit,1]
    assert get(dt,dsp,'compatible').split() == ['qcom,kaanapali-adsp-pas','qcom,sm8550-adsp-pas']
    assert get(dt,dsp,'firmware-name').split() == ['qcom/kaanapali/ylp/'+f for f in ('adsp.mdt','adsp_dtb.mdt')]
    assert get(dt,'/sound','model') == 'YLP-W00-Mic1'
    assert sp.check_output(['fdtget','-l',dt,'/sound']).strip() == b'wcd-capture-dai-link'


tx = '/soc@0/soundwire@7630000'
wcd = tx+'/codec@0,3'
route = ['AMIC1','MIC BIAS1','AMIC3','MIC BIAS3','TX SWR_INPUT4','ADC1_OUTPUT','TX SWR_INPUT9','ADC4_OUTPUT']
def verify_tx(blob):
    assert get(blob,tx,'qcom,ports-lane-control','bu') == '1 2 1 2'
    assert get(blob,tx,'qcom,ports-offset1','bu') == '0 0 0 0'
    assert get(blob,tx,'qcom,ports-sinterval-low','bu') == '1 1 3 3'
    assert get(blob,wcd,'qcom,tx-port-mapping','u') == '3 4 3 4'
    assert get(blob,'/sound','audio-routing') == ' '.join(route)



def status(dt, node):
    # OF treats a present node without a status property as available.
    sp.check_call(['fdtget','-p',dt,node], stdout=sp.DEVNULL)
    return sp.check_output(['fdtget','-d','okay',dt,node,'status'],text=True).strip()


for dt in sys.argv[1:]:
    check_dt(dt)
    verify_tx(dt)
    for host, port in [('9c0000','990000'), ('1ac0000','1a8c000')]:
        h = '/soc@0/geniqup@' + host
        bus = h + '/i2c@' + port
        assert status(dt,h) == get(dt,bus,'status') == 'okay'
        assert not get(dt,bus,'honor,ylp-audio15-observe')
        assert not sp.check_output(['fdtget','-l',dt,bus]).strip()
    for sid in ('3','5'):
        n = '/soc@0/arbiter@c400000/spmi@c426000/pmic@'+sid
        assert not get(dt,n,'honor,ylp-pa6-observe')
        assert get(dt,n,'reg','u') == sid+' 0'
    root = '/ylp-audio16'
    assert get(dt,root,'compatible') == 'honor,ylp-audio16'
    assert get(dt,root,'pinctrl-names') == 'va-active va-idle'
    p = '/soc@0/pinctrl@7760000'
    assert status(dt,p) == 'okay'
    for i,key in enumerate(('active','sleep')):
        assert get(dt,root,'pinctrl-'+str(i),'u') == get(dt,p+'/pa1-va-'+key+'-state','phandle','u')
    tlmm = get(dt,'/soc@0/pinctrl@f100000','phandle','u')
    assert get(dt,root,'reset-gpios','u') == f'{tlmm} 173 0 {tlmm} 176 0'
    print('Mic8 TX, ADSP, two empty I2C buses, PMIC, VA and reset pins match', dt)
