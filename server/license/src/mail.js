// The purchase e-mail with the license key. Sent through Resend when
// RESEND_API_KEY is set; without it the key is still shown on the thank-you
// page and in the Stripe receipt metadata, so a missing mail never loses a sale.

const TEXT = {
  en: {
    subject: 'Your NordLabAI license key',
    body: (k, s, url) => `Thank you for buying NordLabAI.\n\nLicense key: ${k}\nSeats: ${s}\n\nInstall NordLabAI, open Archicad, then NordLab AI > Settings > License, paste the key and click Activate.\n\nDownload: ${url}/download\nManage your seats: ${url}/account\n`,
  },
  ru: {
    subject: 'Ваш лицензионный ключ NordLabAI',
    body: (k, s, url) => `Спасибо за покупку NordLabAI.\n\nКлюч: ${k}\nМест: ${s}\n\nУстановите NordLabAI, откройте Archicad, затем NordLab AI > Настройки > Лицензия, вставьте ключ и нажмите «Активировать».\n\nСкачать: ${url}/download\nУправление местами: ${url}/account\n`,
  },
  de: {
    subject: 'Ihr NordLabAI-Lizenzschlüssel',
    body: (k, s, url) => `Vielen Dank für den Kauf von NordLabAI.\n\nLizenzschlüssel: ${k}\nPlätze: ${s}\n\nInstallieren Sie NordLabAI, öffnen Sie Archicad, dann NordLab AI > Einstellungen > Lizenz, fügen Sie den Schlüssel ein und klicken Sie auf „Aktivieren“.\n\nDownload: ${url}/download\nPlätze verwalten: ${url}/account\n`,
  },
  es: {
    subject: 'Su clave de licencia de NordLabAI',
    body: (k, s, url) => `Gracias por comprar NordLabAI.\n\nClave de licencia: ${k}\nPuestos: ${s}\n\nInstale NordLabAI, abra Archicad, luego NordLab AI > Ajustes > Licencia, pegue la clave y pulse «Activar».\n\nDescarga: ${url}/download\nGestionar puestos: ${url}/account\n`,
  },
};

export async function sendLicenseMail(env, { email, key, seats, lang }, fetchImpl = fetch) {
  if (!env.RESEND_API_KEY || !env.MAIL_FROM || !email) return { sent: false, reason: 'not configured' };
  const t = TEXT[lang] || TEXT.en;
  const res = await fetchImpl('https://api.resend.com/emails', {
    method: 'POST',
    headers: { Authorization: `Bearer ${env.RESEND_API_KEY}`, 'Content-Type': 'application/json' },
    body: JSON.stringify({
      from: env.MAIL_FROM,
      to: [email],
      subject: t.subject,
      text: t.body(key, seats, env.SITE_URL || ''),
    }),
  });
  return { sent: res.ok, reason: res.ok ? '' : `HTTP ${res.status}` };
}
