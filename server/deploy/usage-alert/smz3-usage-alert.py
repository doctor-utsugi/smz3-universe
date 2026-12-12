#!/usr/bin/env python3
"""Daily check of the Oracle account against Always Free: month-to-date cost, A1 cores and memory, block storage
and this month's outbound traffic (vnstat). Sends a Telegram message when A1 goes past its allowance, disk or traffic
pass 70 %, or any cost appears, once a month each. No packages beyond the standard library: the API calls are signed with openssl.

  smz3-usage-alert.py            check and alert
  smz3-usage-alert.py --print    show the numbers, send nothing
  smz3-usage-alert.py --test     send the numbers to Telegram whatever they are

/etc/smz3-usage/oci.conf holds tenancy, user, fingerprint, key_file and region of a read-only API user;
/etc/smz3-usage/telegram.env holds TELEGRAM_TOKEN and TELEGRAM_CHAT_ID (root only, written by the owner).
"""
import base64, datetime, email.utils, hashlib, json, os, subprocess, sys, urllib.parse, urllib.request

CONF, TG, STATE = '/etc/smz3-usage/oci.conf', '/etc/smz3-usage/telegram.env', '/var/lib/smz3-usage/state.json'
AD = 'PeJj:EU-MADRID-1-AD-1'
FREE = {'cores': 2, 'memory': 12, 'storage': 200, 'egress': 10_000}   # Always Free: OCPU, GB, GB, GB a month
# The SMZ3 VM takes the whole A1 allowance, so A1 alerts only past it (where billing starts); the rest at 70 %.
ALERT_AT = {'cores': 1.0001, 'memory': 1.0001, 'storage': 0.70, 'egress': 0.70}
NAMES = {'cores': 'Procesador A1 (OCPU)', 'memory': 'Memoria A1 (GB)', 'storage': 'Disco (GB)', 'egress': 'Tráfico de salida del mes (GB)'}


def read_kv(path):
    out = {}
    for line in open(path):
        if '=' in line and not line.lstrip().startswith('#'):
            k, v = line.split('=', 1)
            out[k.strip()] = v.strip()
    return out


def oci(conf, method, host, path, body=None):
    date = email.utils.formatdate(usegmt=True)
    heads = {'date': date, 'host': host}
    names = ['date', '(request-target)', 'host']
    data = None
    if body is not None:
        data = json.dumps(body).encode()
        heads.update({'x-content-sha256': base64.b64encode(hashlib.sha256(data).digest()).decode(),
                      'content-type': 'application/json', 'content-length': str(len(data))})
        names += ['x-content-sha256', 'content-type', 'content-length']
    lines = [f'(request-target): {method.lower()} {path}' if n == '(request-target)' else f'{n}: {heads[n]}' for n in names]
    sig = subprocess.run(['openssl', 'dgst', '-sha256', '-sign', conf['key_file']], input='\n'.join(lines).encode(),
                         capture_output=True, check=True).stdout
    key_id = f"{conf['tenancy']}/{conf['user']}/{conf['fingerprint']}"
    heads['authorization'] = (f'Signature version="1",keyId="{key_id}",algorithm="rsa-sha256",'
                              f'headers="{" ".join(names)}",signature="{base64.b64encode(sig).decode()}"')
    req = urllib.request.Request(f'https://{host}{path}', data=data, method=method, headers=heads)
    with urllib.request.urlopen(req, timeout=60) as r:
        return json.load(r)


def numbers(conf):
    reg, ten = conf['region'], conf['tenancy']
    q = lambda svc, lim, ad=None: '/20190729/services/{}/limits/{}/resourceAvailability?{}'.format(
        svc, lim, urllib.parse.urlencode({'compartmentId': ten, **({'availabilityDomain': ad} if ad else {})}))
    lim = lambda svc, name, ad=None: oci(conf, 'GET', f'limits.{reg}.oci.oraclecloud.com', q(svc, name, ad)).get('used') or 0
    now = datetime.datetime.now(datetime.timezone.utc)
    start = now.replace(day=1, hour=0, minute=0, second=0, microsecond=0)
    end = (now + datetime.timedelta(days=1)).replace(hour=0, minute=0, second=0, microsecond=0)
    usage = oci(conf, 'POST', f'usageapi.{reg}.oci.oraclecloud.com', '/20200107/usage', {
        'tenantId': ten, 'timeUsageStarted': start.strftime('%Y-%m-%dT%H:%M:%SZ'),
        'timeUsageEnded': end.strftime('%Y-%m-%dT%H:%M:%SZ'), 'granularity': 'MONTHLY', 'queryType': 'COST'})
    cost = sum(float(i.get('computedAmount') or 0) for i in usage.get('items', []))
    currency = next((i.get('currency') for i in usage.get('items', []) if i.get('currency')), 'EUR')
    month = json.loads(subprocess.run(['vnstat', '--json', 'm'], capture_output=True, check=True).stdout)
    tx = month['interfaces'][0]['traffic']['month'][-1]['tx'] if month['interfaces'][0]['traffic']['month'] else 0
    return {'cores': lim('compute', 'standard-a1-core-count', AD), 'memory': lim('compute', 'standard-a1-memory-count', AD),
            'storage': lim('block-storage', 'total-free-storage-gb-regional'), 'egress': round(tx / 1e9, 1)}, cost, currency


def telegram(text):
    t = read_kv(TG)
    data = urllib.parse.urlencode({'chat_id': t['TELEGRAM_CHAT_ID'], 'text': text}).encode()
    urllib.request.urlopen(f"https://api.telegram.org/bot{t['TELEGRAM_TOKEN']}/sendMessage", data=data, timeout=30).read()


def main():
    conf = read_kv(CONF)
    used, cost, cur = numbers(conf)
    table = '\n'.join(f'{NAMES[k]}: {used[k]} de {FREE[k]} ({used[k] / FREE[k]:.0%})' for k in FREE)
    table += f'\nGasto del mes: {cost:.2f} {cur}'
    if '--print' in sys.argv:
        return print(table)
    if '--test' in sys.argv:
        return telegram('Oracle (servidor SMZ3), estado de lo gratuito:\n' + table)
    month = datetime.date.today().strftime('%Y-%m')
    try:
        state = json.load(open(STATE))
    except (OSError, ValueError):
        state = {}
    sent = set(state.get(month, []))
    new = [k for k in FREE if used[k] / FREE[k] >= ALERT_AT[k] and k not in sent]
    if cost > 0 and 'cost' not in sent:
        new.append('cost')
    if not new:
        return
    what = ', '.join('gasto de dinero' if k == 'cost' else NAMES[k] for k in new)
    telegram(f'Aviso de Oracle (servidor SMZ3): {what} por encima de lo previsto.\n' + table)
    os.makedirs(os.path.dirname(STATE), exist_ok=True)
    json.dump({month: sorted(sent | set(new))}, open(STATE, 'w'))


if __name__ == '__main__':
    main()
